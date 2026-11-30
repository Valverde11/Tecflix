#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>

// Métricas que junta el load test durante una etapa.
namespace tecflix::loadtest {

// Histograma de latencias con cubetas de potencias de 2 en microsegundos (1, 2, 4, 8 µs...).
// Ocupa poco y se puede sumar entre hilos; a cambio, un percentil se reporta como el límite
// superior de su cubeta (precisión de un factor 2).
class LatencyHistogram {
public:
    void Observe(std::uint64_t microseconds) noexcept;
    void Merge(const LatencyHistogram& other) noexcept;
    std::uint64_t Count() const noexcept;
    double PercentileMilliseconds(double percentile) const;

private:
    std::array<std::uint64_t, 64> buckets_{};
    std::uint64_t count_ = 0;
};

// Resultados de una ruta. Es fallo todo lo que no sea 2xx, una respuesta 2xx con
// contenido inválido o una petición sin respuesta (código 0).
struct RouteMetrics {
    std::uint64_t requests = 0;
    std::uint64_t failures = 0;
    std::map<int, std::uint64_t> status_codes;
    LatencyHistogram latency;

    void Record(std::uint64_t microseconds, int status_code,
                bool response_valid = true);
    void Merge(const RouteMetrics& other);
};

// Métricas por ruta ("GET /api/videos/:id" ...). Seguro entre hilos; aun así, cada
// usuario virtual usa el suyo y se combinan al final para no competir por el mutex.
class MetricsCollector {
public:
    void Record(const std::string& route, std::uint64_t microseconds,
                int status_code, bool response_valid = true);
    void Merge(const std::map<std::string, RouteMetrics>& routes);
    std::map<std::string, RouteMetrics> Snapshot() const;

private:
    mutable std::mutex mutex_;
    std::map<std::string, RouteMetrics> routes_;
};

}  // namespace tecflix::loadtest
