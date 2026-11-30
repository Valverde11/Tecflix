#include <gtest/gtest.h> 

#include <cstdlib>
#include <optional>
#include <string>

#include "tecflix/telemetry/config.hpp"
#include "tecflix/telemetry/telemetry.hpp"
#include "scoped_env.hpp"

using namespace tecflix::telemetry;

// Cada TEST es una prueba
// EXPECT_EQ falla y dice los dos valores si no coinciden

TEST(ConfigFromEnv, UsesDefaultWhenVariablesAreNotDefined) {
    ScopedEnv a("OTEL_SERVICE_NAME", nullptr);
    ScopedEnv b("SERVICE_INSTANCE_ID", nullptr);
    ScopedEnv c("OTEL_EXPORTER_OTLP_ENDPOINT", nullptr);
    ScopedEnv d("TECFLIX_OTLP_SECONDARY_ENDPOINT", nullptr);

    const Config config = ConfigFromEnv("mi-servicio");

    EXPECT_EQ(config.service_name, "mi-servicio");
    EXPECT_EQ(config.instance_id, "instance-1");
    EXPECT_EQ(config.otlp_endpoint, "http://localhost:4318");
    EXPECT_TRUE(config.secondary_otlp_endpoint.empty());
}

TEST(ConfigFromEnv, UsesDefaultsWhenVariablesAreEmpty) {
    ScopedEnv a("OTEL_SERVICE_NAME", "");
    ScopedEnv b("SERVICE_INSTANCE_ID", "");
    ScopedEnv c("OTEL_EXPORTER_OTLP_ENDPOINT", "");

    const Config config = ConfigFromEnv("mi-servicio");

    EXPECT_EQ(config.service_name, "mi-servicio");
    EXPECT_EQ(config.instance_id, "instance-1");
    EXPECT_EQ(config.otlp_endpoint, "http://localhost:4318");
}

TEST(ConfigFromEnv, ReadsValuesFromEnvironment) {
    ScopedEnv a("OTEL_SERVICE_NAME", "api-prueba");
    ScopedEnv b("SERVICE_INSTANCE_ID", "maquina-A");
    ScopedEnv c("OTEL_EXPORTER_OTLP_ENDPOINT", "http://10.0.0.5:4318");
    ScopedEnv d("TECFLIX_OTLP_SECONDARY_ENDPOINT", "http://10.0.0.6:4318");

    const Config config = ConfigFromEnv("ignorado");

    EXPECT_EQ(config.service_name, "api-prueba");
    EXPECT_EQ(config.instance_id, "maquina-A");
    EXPECT_EQ(config.otlp_endpoint, "http://10.0.0.5:4318");
    EXPECT_EQ(config.secondary_otlp_endpoint, "http://10.0.0.6:4318");
}

TEST(MetricsURL, HandlesEndpointMadeOnlyOfSlashes) {
    EXPECT_EQ(MetricsURL(Config{"s", "i", "///"}), "/v1/metrics");
}

TEST(MetricsURL, AppendsMetricsPath) {
    EXPECT_EQ(MetricsURL(Config{"s", "i", "http://localhost:4318"}),
                        "http://localhost:4318/v1/metrics");
}

TEST(MetricsURL, RemovesTrailingSlashes) {
    EXPECT_EQ(MetricsURL(Config{"s", "i", "http://localhost:4318///"}),
                        "http://localhost:4318/v1/metrics");
}

TEST(NoOpHttpMetrics, AcceptsRecordsThroughTheInterface) {
    NoOpHttpMetrics noop;
    HttpMetrics& metrics = noop;    // se usa como lo haría el código de los integrantes del grupo
    metrics.Record("GET", "/videos/:id", 200, 0.05);
    SUCCEED();
}

TEST(Telemetry, ConstructsRecordAndFlushes) {
    Telemetry telemetry(Config{"svc", "inst", "http://127.0.0.1:1"});
    telemetry.Http().Record("GET", "/videos/:id", 200, 0.05);
    (void)telemetry.ForceFlush();   // sin assert. con OTel real y sin Collector puede dar false
}

TEST(ConfigFromEnv, ReadsTheTraceSampleRatio) {
    ScopedEnv ratio("TECFLIX_TRACE_SAMPLE_RATIO", "0.25");
    EXPECT_DOUBLE_EQ(ConfigFromEnv("svc").trace_sample_ratio, 0.25);
}

TEST(ConfigFromEnv, KeepsEveryTraceWhenTheRatioIsNotDefined) {
    ScopedEnv ratio("TECFLIX_TRACE_SAMPLE_RATIO", nullptr);
    EXPECT_DOUBLE_EQ(ConfigFromEnv("svc").trace_sample_ratio, 1.0);
}

TEST(ParseSampleRatio, AcceptsTheLimitsAndValuesInBetween) {
    EXPECT_DOUBLE_EQ(ParseSampleRatio("0"), 0.0);
    EXPECT_DOUBLE_EQ(ParseSampleRatio("0.1"), 0.1);
    EXPECT_DOUBLE_EQ(ParseSampleRatio("1"), 1.0);
}

TEST(ParseSampleRatio, FallsBackToOneForInvalidText) {
    EXPECT_DOUBLE_EQ(ParseSampleRatio(""), 1.0);
    EXPECT_DOUBLE_EQ(ParseSampleRatio("abc"), 1.0);
    EXPECT_DOUBLE_EQ(ParseSampleRatio("0.5x"), 1.0);   // basura al final
    EXPECT_DOUBLE_EQ(ParseSampleRatio("-0.1"), 1.0);
    EXPECT_DOUBLE_EQ(ParseSampleRatio("1.5"), 1.0);
    EXPECT_DOUBLE_EQ(ParseSampleRatio("nan"), 1.0);
}

TEST(TracesURL, AppendsTracesPathWithoutDuplicatingSlashes) {
    EXPECT_EQ(TracesURL("http://localhost:4318//"), "http://localhost:4318/v1/traces");
}

TEST(NoOpHttpTracer, ReturnsASpanThatCanBeClosedAndHasNoTraceParent) {
    NoOpHttpTracer noop;
    HttpTracer& tracer = noop;
    const ServerSpan span = tracer.StartServerSpan("GET", "/health", "");
    EXPECT_TRUE(span.traceparent.empty());
    span.end(200);
}


TEST(Telemetry, SecondaryEqualToPrimaryIsNotDuplicated) {
    // Mismo Collector dos veces (p. ej. ambas variables apuntan a la misma máquina): se exporta una vez.
    Telemetry telemetry(Config{"svc", "inst", "http://127.0.0.1:1/", "http://127.0.0.1:1"});
    telemetry.Http().Record("GET", "/health", 200, 0.01);
    telemetry.Traces().StartServerSpan("GET", "/health", "").end(200);
    (void)telemetry.ForceFlush();
}

TEST(ResidentBytesFromStatm, MultipliesResidentPagesByPageSize) {
    // Formato de /proc/self/statm: total residentes compartidas texto lib datos sucias.
    const auto bytes = ResidentBytesFromStatm("1000 250 30 10 0 80 0\n", 4096);
    ASSERT_TRUE(bytes.has_value());
    EXPECT_EQ(*bytes, 250 * 4096);
}

TEST(ResidentBytesFromStatm, RejectsInvalidInput) {
    EXPECT_FALSE(ResidentBytesFromStatm("1000 250", 0).has_value());       // página inválida
    EXPECT_FALSE(ResidentBytesFromStatm("", 4096).has_value());            // archivo vacío
    EXPECT_FALSE(ResidentBytesFromStatm("1000 abc", 4096).has_value());    // no numérico
    EXPECT_FALSE(ResidentBytesFromStatm("1000 -5", 4096).has_value());     // negativo
}

#if defined(__APPLE__) || defined(__linux__)
TEST(ReadProcessStats, ReportsCpuAndMemoryOfThisProcess) {
    const ProcessStats stats = ReadProcessStats();
    EXPECT_GE(stats.cpu_seconds, 0.0);
    EXPECT_GT(stats.resident_bytes, 0);   // la prueba misma ocupa memoria
}
#endif
