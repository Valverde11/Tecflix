#include "tecflix/VideoService.h"
#include "tecflix/QuotaClient.h"
#include "shared/http/thread_pool.hpp"
#ifdef TECFLIX_REAL_TELEMETRY
#include "tecflix/telemetry/telemetry.hpp"
#endif

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#ifndef _WIN32
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace {

constexpr std::uint64_t kMaxUploadBytes = 2ULL * 1024 * 1024 * 1024;

#ifndef _WIN32
class StorageWriterLock {
public:
    ~StorageWriterLock() {
        if (fd_ >= 0) close(fd_);
    }

    bool acquire(const std::filesystem::path& storage) {
        std::error_code error;
        std::filesystem::create_directories(storage, error);
        if (error) return false;
        // FFmpeg inherits this descriptor. After an API crash the lock stays
        // held until any surviving transcoder has stopped writing.
        fd_ = open((storage / ".tecflix-writer.lock").c_str(), O_CREAT | O_RDWR, 0600);
        return fd_ >= 0 && flock(fd_, LOCK_EX | LOCK_NB) == 0;
    }

private:
    int fd_ = -1;
};
#endif

std::string environment_variable(const char* name, const char* fallback) {
#ifdef _WIN32
    char* value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, name) != 0 || value == nullptr) return fallback;
    std::string result(value);
    std::free(value);
    return result;
#else
    const char* value = std::getenv(name);
    return value ? value : fallback;
#endif
}

unsigned short server_port() {
    const auto value = environment_variable("TECFLIX_PORT", "");
    if (value.empty()) return 8080;

    char* end = nullptr;
    const long port = std::strtol(value.c_str(), &end, 10);
    if (end == value.c_str() || *end != '\0' || port < 1 || port > 65535) return 8080;
    return static_cast<unsigned short>(port);
}

} // namespace

int main() {
    const auto storage = environment_variable("TECFLIX_STORAGE", "data");
    const auto ffmpeg_executable = environment_variable("TECFLIX_FFMPEG", "ffmpeg");
    const auto worker_count =
        std::clamp<unsigned>(std::thread::hardware_concurrency(), 1, 4);

    const auto secret = environment_variable("AUTH_SECRET", "");
    if (secret.size() < tecflix::auth::JwtValidator::kMinSecretSize) {
        std::cerr << "AUTH_SECRET debe tener al menos 32 bytes\n";
        return 1;
    }
    const tecflix::auth::JwtValidator validator(secret);
    tecflix::FfmpegTranscoder transcoder(ffmpeg_executable);
    std::shared_ptr<const tecflix::QuotaClient> quota_client;
    if (environment_variable("TECFLIX_ENABLE_QUOTAS", "0") == "1") {
        const auto service_secret = environment_variable("SERVICE_SECRET", "");
        if (service_secret.empty()) {
            std::cerr << "SERVICE_SECRET is required when quotas are enabled\n";
            return 1;
        }
        const auto quota_host = environment_variable("TECFLIX_USER_SERVICE_HOST", "127.0.0.1");
        const auto port_string = environment_variable("TECFLIX_USER_SERVICE_PORT", "8081");
        char* end = nullptr;
        const long port = std::strtol(port_string.c_str(), &end, 10);
        if (end == port_string.c_str() || *end != '\0' || port < 1 || port > 65535) {
            std::cerr << "Invalid TECFLIX_USER_SERVICE_PORT\n";
            return 1;
        }
        quota_client = std::make_shared<tecflix::QuotaClient>(
            quota_host, static_cast<int>(port), service_secret);
    }
    std::string metadata_host;
    int metadata_port = 0;
    if (environment_variable("TECFLIX_ENABLE_METADATA_AUTH", "0") == "1") {
        metadata_host = environment_variable("TECFLIX_METADATA_HOST", "127.0.0.1");
        const auto port_string = environment_variable("TECFLIX_METADATA_PORT", "8082");
        char* end = nullptr;
        const long parsed = std::strtol(port_string.c_str(), &end, 10);
        if (end == port_string.c_str() || *end != '\0' || parsed < 1 || parsed > 65535) {
            std::cerr << "Invalid TECFLIX_METADATA_PORT\n";
            return 1;
        }
        metadata_port = static_cast<int>(parsed);
    }
    // Segundos que streaming recuerda la visibilidad de un video confirmada por
    // metadata (0 = preguntar siempre). Es también el tiempo máximo que tarda en
    // aplicarse un cambio de público a privado.
    constexpr long kDefaultMetadataCacheSeconds = 0;
    long metadata_cache_seconds = kDefaultMetadataCacheSeconds;
    {
        const auto value = environment_variable("TECFLIX_METADATA_CACHE_SECONDS", "");
        if (!value.empty()) {
            char* end = nullptr;
            const long parsed = std::strtol(value.c_str(), &end, 10);
            if (end == value.c_str() || *end != '\0' || parsed < 0 || parsed > 3600) {
                std::cerr << "Invalid TECFLIX_METADATA_CACHE_SECONDS\n";
                return 1;
            }
            metadata_cache_seconds = parsed;
        }
    }
 #ifndef _WIN32
    StorageWriterLock writer_lock;
    if (environment_variable("TECFLIX_STREAMING_EXCLUSIVE_STORAGE", "0") == "1" &&
        !writer_lock.acquire(storage)) {
        std::cerr << "No se pudo obtener el bloqueo exclusivo del almacenamiento de streaming\n";
        return 1;
    }
#else
    if (environment_variable("TECFLIX_STREAMING_EXCLUSIVE_STORAGE", "0") == "1") {
        std::cerr << "El bloqueo exclusivo de streaming requiere macOS o Linux\n";
        return 1;
    }
#endif
    tecflix::VideoService videos(storage, worker_count,
                                 std::move(transcoder), validator, quota_client,
                                 metadata_host, metadata_port,
                                 std::chrono::seconds(metadata_cache_seconds));

#ifdef TECFLIX_REAL_TELEMETRY
    const auto telemetry_config = tecflix::telemetry::ConfigFromEnv("streaming-service");
    tecflix::telemetry::Telemetry telemetry(telemetry_config);
    videos.EnableMetrics(
        [&telemetry](const std::string& method, const std::string& route, int status,
                     double seconds) { telemetry.Http().Record(method, route, status, seconds); },
        [&telemetry](const std::string& method, const std::string& route,
                     const std::string& traceparent) {
            auto span = telemetry.Traces().StartServerSpan(method, route, traceparent);
            return tecflix::observability::HttpMetricsTracker::Span{std::move(span.traceparent),
                                                                    std::move(span.end)};
        });
#endif
    httplib::Server server;
    server.set_payload_max_length(kMaxUploadBytes);
    // Antes: ThreadPool(8) fijo. Con 32-64 clientes keep-alive, 8 hilos quedaban tomados
    // por conexiones ociosas y el resto vencía en la cola (ver shared/http/thread_pool.hpp).
    tecflix::http::ConfigureThreadPool(server);
    videos.register_routes(server, environment_variable("CORS_ORIGIN", ""));
    const auto port = server_port();
    std::cout << "Tecflix API listening on 0.0.0.0:" << port << '\n';
    const bool started = server.listen("0.0.0.0", port);

#ifdef TECFLIX_REAL_TELEMETRY
    if (!telemetry.ForceFlush()) {
        std::cerr << "No se pudieron exportar todas las métricas de streaming\n";
    }
#endif
    if (!started) {
        std::cerr << "Could not start HTTP server\n";
        return 1;
    }
    return 0;
}
