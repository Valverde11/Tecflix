#include "tecflix/loadtest/metrics.hpp"

#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {

int failures = 0;

void Check(bool condition, const char* description) {
    if (!condition) {
        ++failures;
        std::cerr << "FALLO: " << description << '\n';
    }
}

void CheckThrows(const std::function<void()>& action, const char* description) {
    try {
        action();
        Check(false, description);
    } catch (const std::invalid_argument&) {
    }
}

void CheckThrowsMessage(const std::function<void()>& action,
                        const std::string& expected,
                        const char* description) {
    try {
        action();
        Check(false, description);
    } catch (const std::invalid_argument& error) {
        Check(error.what() == expected, description);
    }
}

void TestHistogramQuantilesAndEmptySamples() {
    tecflix::loadtest::LatencyHistogram histogram;
    Check(histogram.Count() == 0, "histograma inicia vacío");
    Check(histogram.PercentileMilliseconds(0.95) == 0.0,
          "percentil vacío es cero");
    histogram.Observe(1000);
    histogram.Observe(16000);
    histogram.Observe(128000);
    Check(histogram.Count() == 3, "registra la cantidad de observaciones");
    Check(histogram.PercentileMilliseconds(0.50) == 16.384,
          "p50 usa el límite superior del bucket");
    Check(histogram.PercentileMilliseconds(0.95) == 131.072,
          "p95 usa el límite superior del bucket");
    CheckThrows([&] { histogram.PercentileMilliseconds(0.0); },
                "rechaza percentil cero");
    CheckThrows([&] { histogram.PercentileMilliseconds(1.1); },
                "rechaza percentil mayor a uno");
}

void TestRouteMetricsCountHttpAndValidationFailures() {
    tecflix::loadtest::RouteMetrics metrics;
    metrics.Record(1000, 200);
    metrics.Record(2000, 503);
    metrics.Record(3000, 200, false);

    Check(metrics.requests == 3, "cuenta solicitudes");
    Check(metrics.failures == 2, "cuenta HTTP no exitosos y validación fallida");
    Check(metrics.status_codes.at(200) == 2, "agrupa códigos HTTP repetidos");
    Check(metrics.status_codes.at(503) == 1, "conserva código HTTP de rechazo");
    Check(metrics.latency.Count() == 3, "mide latencia de cada solicitud");
}

void TestCollectorMergeCombinesWorkerShards() {
    tecflix::loadtest::MetricsCollector first;
    tecflix::loadtest::MetricsCollector second;
    first.Record("GET /health", 1000, 200);
    second.Record("GET /health", 4000, 503);

    tecflix::loadtest::MetricsCollector combined;
    combined.Merge(first.Snapshot());
    combined.Merge(second.Snapshot());
    const auto route = combined.Snapshot().at("GET /health");
    Check(route.requests == 2, "fusiona solicitudes de shards separados");
    Check(route.failures == 1, "fusiona fallas de shards separados");
    Check(route.latency.Count() == 2, "fusiona histogramas sin guardar muestras");
}

void TestHistogramCoversZeroOneAndMaximumBuckets() {
    tecflix::loadtest::LatencyHistogram histogram;
    histogram.Observe(0);
    histogram.Observe(1);
    histogram.Observe(2);
    histogram.Observe(std::numeric_limits<std::uint64_t>::max());

    Check(histogram.Count() == 4,
          "cuenta observaciones en los límites del histograma");
    Check(histogram.PercentileMilliseconds(0.50) == 0.001,
          "observaciones cero y uno quedan en el primer bucket");
    Check(histogram.PercentileMilliseconds(0.75) == 0.002,
          "observación de dos microsegundos cae en el bucket siguiente");
    Check(histogram.PercentileMilliseconds(1.0) ==
              static_cast<double>(1ULL << 63) / 1000.0,
          "satura en el último bucket para uint64 máximo");
}

void TestHistogramInvalidPercentilesReportExpectedMessage() {
    tecflix::loadtest::LatencyHistogram histogram;
    const std::string expected =
        "El percentil debe estar en el intervalo (0, 1]";
    CheckThrowsMessage(
        [&] { histogram.PercentileMilliseconds(0.0); },
        expected, "informa percentil cero");
    CheckThrowsMessage(
        [&] { histogram.PercentileMilliseconds(1.1); },
        expected, "informa percentil mayor a uno");
}

void TestMergingEmptyMetricsPreservesEmptySnapshot() {
    tecflix::loadtest::MetricsCollector collector;
    collector.Merge({});
    Check(collector.Snapshot().empty(),
          "fusionar un shard vacío no agrega rutas");

    tecflix::loadtest::RouteMetrics route;
    tecflix::loadtest::RouteMetrics merged;
    merged.Merge(route);
    Check(merged.requests == 0 && merged.failures == 0 &&
              merged.status_codes.empty() && merged.latency.Count() == 0,
          "fusionar métricas vacías conserva contadores vacíos");
}

}  // namespace

int main() {
    TestHistogramQuantilesAndEmptySamples();
    TestRouteMetricsCountHttpAndValidationFailures();
    TestCollectorMergeCombinesWorkerShards();
    TestHistogramCoversZeroOneAndMaximumBuckets();
    TestHistogramInvalidPercentilesReportExpectedMessage();
    TestMergingEmptyMetricsPreservesEmptySnapshot();
    if (failures != 0) {
        std::cerr << failures << " prueba(s) fallida(s)\n";
        return 1;
    }
    std::cout << "Pruebas de métricas loadtest: OK\n";
    return 0;
}
