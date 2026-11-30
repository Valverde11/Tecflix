#pragma once

#include <httplib.h>

#include <chrono>
#include <functional>
#include <mutex>
#include <regex>
#include <string>
#include <unordered_map>
#include <utility>

// Medición de cada petición HTTP (métricas y trazas) que comparten users, metadata y
// streaming. No depende de OpenTelemetry: cada servicio le pasa funciones que sí lo usan
// (ver el main.cpp de cada API); sin ellas, o con la telemetría apagada, no mide nada.
namespace tecflix::observability {

// Convierte la URL real en la ruta genérica que se usa como etiqueta
// ("/api/videos/0123…" → "/api/videos/:id"). Con ids reales habría una serie de
// Prometheus por cada video o usuario; lo que no se reconoce queda como "/other".
inline std::string NormalizeRoute(const std::string& path) {
    static const std::regex video_id(R"(/[a-f0-9]{32}(?=/|$))");
    static const std::regex numeric_id(R"(/[0-9]+(?=/|$))");
    static const std::regex segment(R"(/segment_[0-9]{5}\.ts$)");
    if (path.size() > 180 || path.find('?') != std::string::npos) return "/other";
    std::string route = std::regex_replace(path, video_id, "/:id");
    route = std::regex_replace(route, numeric_id, "/:id");
    route = std::regex_replace(route, segment, "/:segment");
    // Solo se aceptan como etiqueta las rutas conocidas de las tres APIs.
    static const std::regex known(
        R"(^(/health|/api/videos(?:/:id(?:/index\.m3u8|/segments/:segment)?)?|/api/metadata/videos(?:/:id|/usage)?|/api/auth/(?:login|register)|/api/users(?:/:id(?:/quota(?:/usage)?)?)?|/api/users/me|/api/metadata/health)$)");
    return std::regex_match(route, known) ? route : "/other";
}

// Mide cada petición de principio a fin. El servidor llama a Begin en su
// pre_routing_handler (antes de buscar la ruta) y a End en su logger (cuando la respuesta
// ya está lista). Es opcional: si un servicio no lo activa, las rutas funcionan igual.
// Es seguro usarlo desde varios hilos a la vez.
class HttpMetricsTracker {
public:
    // Anota una petición terminada: método, ruta normalizada, código HTTP y segundos.
    using Recorder = std::function<void(const std::string&, const std::string&, int, double)>;

    // Span abierto para una petición: su "traceparent" W3C (se reenvía a otros servicios
    // para que sus spans entren en la misma traza) y la función que lo cierra con el
    // código final.
    struct Span {
        std::string traceparent;
        std::function<void(int status_code)> end;
    };
    // Recibe el método, la ruta normalizada y el encabezado "traceparent" que llegó.
    using SpanStarter = std::function<Span(const std::string&, const std::string&,
                                           const std::string&)>;

    // start_span vacío = solo métricas, sin trazas.
    explicit HttpMetricsTracker(Recorder recorder, SpanStarter start_span = nullptr)
        : recorder_(std::move(recorder)), start_span_(std::move(start_span)) {}

    // Toma la hora de inicio y, si hay trazas, abre el span de la petición.
    void Begin(const httplib::Request& request) {
        InFlight entry{std::chrono::steady_clock::now(), {}};
        if (start_span_) {
            try {
                entry.span = start_span_(request.method, NormalizeRoute(request.path),
                                         request.get_header_value(kTraceParentHeader));
            } catch (...) {
                entry.span = {};  // Sin span la petición igual se atiende y se mide.
            }
        }
        std::lock_guard<std::mutex> lock(mutex_);
        in_flight_[&request] = std::move(entry);
    }

    // Anota la duración y el código, y cierra el span. Un código menor que 100 (el
    // manejador no puso ninguno o lanzó una excepción) se anota como 500.
    void End(const httplib::Request& request, const httplib::Response& response) {
        InFlight entry;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const auto it = in_flight_.find(&request);
            if (it == in_flight_.end()) return;
            entry = std::move(it->second);
            in_flight_.erase(it);
        }
        const double seconds = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - entry.start).count();
        const int status = response.status < 100 ? 500 : response.status;
        // La observabilidad nunca debe cambiar el resultado de una petición, y si falla la
        // métrica el span se cierra igual (y al revés).
        try {
            recorder_(request.method, NormalizeRoute(request.path), status, seconds);
        } catch (...) {
            // Ignorado a propósito: se pierde la métrica, no la respuesta.
        }
        try {
            if (entry.span.end) entry.span.end(status);
        } catch (...) {
            // Ignorado a propósito: se pierde el span, no la respuesta.
        }
    }

    // "traceparent" del span abierto para `request`, para reenviarlo en las llamadas a
    // otros servicios que se hagan mientras se atiende. Vacío si no hay trazas o si la
    // petición no se está midiendo.
    std::string TraceParent(const httplib::Request& request) const {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = in_flight_.find(&request);
        return it == in_flight_.end() ? std::string{} : it->second.span.traceparent;
    }

    static constexpr const char* kTraceParentHeader = "traceparent";

private:
    // Una petición en curso: cuándo empezó y su span.
    struct InFlight {
        std::chrono::steady_clock::time_point start;
        Span span;
    };

    Recorder recorder_;
    SpanStarter start_span_;
    mutable std::mutex mutex_;
    // La clave es la dirección del Request: httplib usa el mismo objeto desde
    // pre_routing_handler hasta logger, y es único mientras la petición está en curso.
    std::unordered_map<const httplib::Request*, InFlight> in_flight_;
};

}  // namespace tecflix::observability
