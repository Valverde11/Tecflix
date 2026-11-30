#pragma once

#include "tecflix/FfmpegTranscoder.h"
#include "tecflix/UploadRecordStore.h"
#include "tecflix/QuotaClient.h"
#include <tecflix/auth/jwt_validator.hpp>

#include <httplib.h>

#include <chrono>
#include <condition_variable>
#include <functional>
#include <cstdint>
#include <cstddef>
#include <deque>
#include <filesystem>
#include <mutex>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "shared/observability/http_metrics.hpp"
namespace tecflix {

// Estado de un video dentro de streaming (lo que devuelve GET /api/videos/:id).
enum class JobStatus { queued, processing, ready, failed };

// Núcleo de la API de streaming.
//
// - Recibe la subida del video (POST /api/videos), la guarda como source.bin y la encola.
// - Unos hilos trabajadores la transcodifican con FFmpeg a HLS (index.m3u8 + segmentos .ts).
// - Sirve el estado, la playlist y los segmentos al reproductor (Shaka), después de
//   comprobar con metadata si el video es público o si quien pide es el dueño.
// - Reserva y libera la cuota del usuario en la API de usuarios. Cada operación tiene un
//   id fijo y queda anotada en disco (UploadRecordStore) antes de llamar, así que se puede
//   reintentar tras una caída sin cobrar ni devolver dos veces.
//
// Concurrencia: status_mutex_ protege records_/statuses_/owners_; queue_mutex_ la cola de
// transcodificación; las llamadas HTTP (metadata, cuota) nunca se hacen con un mutex tomado.
class VideoService {
public:
    // storage_directory: carpeta con un subdirectorio por video.
    // worker_count: hilos de transcodificación.
    // quota_client: nulo = sin control de cuota (modo de pruebas y despliegues sin users).
    // metadata_host/port: vacío o 0 = modo antiguo, solo el dueño ve sus videos.
    // metadata_cache_ttl: cuánto se reutiliza la visibilidad confirmada por metadata (0 = no).
    // Al construirse retoma el trabajo pendiente que quedó en disco (ver el .cpp).
    VideoService(std::filesystem::path storage_directory,
                 std::size_t worker_count,
                 FfmpegTranscoder transcoder,
                 const tecflix::auth::JwtValidator& validator,
                 std::shared_ptr<const QuotaClient> quota_client = nullptr,
                 std::string metadata_host = "", int metadata_port = 0,
                 std::chrono::milliseconds metadata_cache_ttl = std::chrono::milliseconds::zero());
    // Detiene el hilo de reintentos y espera a que los trabajadores terminen su video actual.
    ~VideoService();

    VideoService(const VideoService&) = delete;
    VideoService& operator=(const VideoService&) = delete;

    // Registra las rutas HTTP y el CORS. cors_origin vacío acepta solo la web local (:5173).
    void register_routes(httplib::Server& server, std::string cors_origin = {});

    using MetricsCallback = std::function<void(const std::string&, const std::string&, int, double)>;
    using SpanStarter = tecflix::observability::HttpMetricsTracker::SpanStarter;
    // Activa métricas por petición. Llamar antes de register_routes.
    // start_span es opcional: si se da, cada petición abre además un span de la traza y
    // la consulta a metadata se reenvía con su traceparent (queda como hija en la traza).
    void EnableMetrics(MetricsCallback callback, SpanStarter start_span = nullptr);

private:
    // --- Rutas HTTP ---
    void upload(const httplib::Request& request,
                httplib::Response& response,
                const httplib::ContentReader& read_body);
    void delete_video(const httplib::Request& request, httplib::Response& response,
                      const std::string& video_id);
    // Envía el segmento .ts por partes, sin cargarlo entero en memoria.
    void stream_segment(const std::filesystem::path& path,
                        httplib::Response& response) const;

    // --- Autenticación y permisos ---
    // Valida "Authorization: Bearer <JWT>". Si falla, ya dejó la respuesta 401 escrita.
    std::optional<tecflix::auth::JwtClaims> authenticate(
        const httplib::Request& request, httplib::Response& response) const;
    // true si quien pide puede ver el video (público o dueño). Si no, deja escrita la
    // respuesta de error (401/403/404/503).
    bool authorize_video(const httplib::Request& request,
                         httplib::Response& response,
                         const std::string& video_id) const;
    // Caché corto de la visibilidad confirmada por metadata (optimización O4).
    std::optional<bool> cached_visibility(const std::string& video_id) const;
    void remember_visibility(const std::string& video_id, bool is_public) const;

    // --- Transcodificación ---
    void worker_loop();
    // false si la cola está llena o el servicio se está apagando.
    bool enqueue(const std::string& video_id);
    std::optional<JobStatus> find_status(const std::string& video_id) const;
    // Guarda el estado en disco y luego en memoria; si no se pudo guardar, queda failed.
    void set_status(const std::string& video_id, JobStatus status);

    // --- Cuota y recuperación ---
    // Devuelve al usuario los bytes cobrados por este video (operación idempotente).
    void release_quota(const std::string& video_id);
    // Reintenta una reserva cuyo resultado quedó en duda (timeout, caída de users).
    void retry_pending_reservation(const std::string& video_id);
    // Hilo que cada segundo reintenta reservas, liberaciones y borrados pendientes.
    void retry_loop();
    // Termina un borrado ya anotado en disco: libera la cuota y borra los archivos.
    // true si terminó; false si queda pendiente para reintento.
    bool finalize_deletion(const std::string& video_id);
    void save_record(const UploadRecord& record);

    // Respuesta de error JSON: {"error":"<message>"}.
    static void error(httplib::Response& response, int code, const char* message);

    std::shared_ptr<tecflix::observability::HttpMetricsTracker> metrics_tracker_;
    std::filesystem::path storage_directory_;
    FfmpegTranscoder transcoder_;
    UploadRecordStore record_store_;
    std::shared_ptr<const QuotaClient> quota_client_;
    std::string metadata_host_;
    int metadata_port_ = 0;
    // Visibilidad confirmada por metadata, por video, durante metadata_cache_ttl_
    // (cero = sin caché). Solo guarda respuestas 200 cuyo owner coincide.
    struct CachedVisibility {
        bool is_public = false;
        std::chrono::steady_clock::time_point expires_at;
    };
    std::chrono::milliseconds metadata_cache_ttl_{0};
    mutable std::mutex metadata_cache_mutex_;
    mutable std::unordered_map<std::string, CachedVisibility> metadata_cache_;
    const tecflix::auth::JwtValidator& validator_;

    // Estado de cada video. records_ es la copia en memoria de lo que hay en disco;
    // statuses_ y owners_ son lo que consultan las rutas (un video borrado sale de ahí
    // antes de borrar sus archivos, para que nadie más lo pueda pedir).
    mutable std::mutex status_mutex_;
    std::unordered_map<std::string, UploadRecord> records_;
    std::unordered_map<std::string, JobStatus> statuses_;
    std::unordered_map<std::string, std::uint64_t> owners_;

    std::mutex deletion_mutex_;      // un DELETE a la vez (incluye su liberación de cuota)
    std::mutex quota_action_mutex_;  // una liberación de cuota a la vez

    // Hilo de reintentos.
    std::mutex retry_mutex_;
    std::condition_variable retry_ready_;
    bool stop_retry_ = false;
    std::thread retry_thread_;

    // Cola de transcodificación y sus trabajadores.
    std::mutex queue_mutex_;
    std::condition_variable queue_ready_;
    std::deque<std::string> jobs_;
    bool stopping_ = false;
    std::vector<std::thread> workers_;
};

}  // namespace tecflix
