#include <gtest/gtest.h>

#include <future>
#include <string>
#include <thread>
#include <httplib.h>
#include <chrono>
#include <mutex>

#include "scoped_env.hpp"
#include "tecflix/telemetry/telemetry.hpp"

using namespace tecflix::telemetry;

TEST(TelemetryExport, SendsRouteInstanceAndCustomBucketsToCollector) {
    ScopedEnv protocol("OTEL_EXPORTER_OTLP_METRICS_PROTOCOL", "http/json");  // texto legible

    httplib::Server collector;
    std::mutex mutex;
    std::string body;                   // acumula TODO lo recibido
    std::once_flag first_request;
    std::promise<void> received;
    collector.Post("/v1/metrics", [&](const httplib::Request& req, httplib::Response& res) {
        std::lock_guard<std::mutex> lock(mutex);
        body += req.body;
        std::call_once(first_request, [&] { received.set_value(); });
        res.status = 200;
        res.set_content("{}", "application/json");
    });

    const int port = collector.bind_to_any_port("127.0.0.1");
    ASSERT_GT(port, 0);
    std::thread server([&] { collector.listen_after_bind(); });

    {
        Telemetry telemetry(Config{"api-test", "maquina-test",
                                   "http://127.0.0.1:" + std::to_string(port)});
        telemetry.Http().Record("GET", "/videos/:id", 200, 0.05);
        EXPECT_TRUE(telemetry.ForceFlush());
    }

    auto future = received.get_future();
    const bool arrived = future.wait_for(std::chrono::seconds(5)) == std::future_status::ready;
    collector.stop();
    server.join();
    ASSERT_TRUE(arrived) << "El Collector falso no recibió nada";

    const std::lock_guard<std::mutex> lock(mutex);
    EXPECT_NE(body.find("/videos/:id"), std::string::npos);
    EXPECT_NE(body.find("maquina-test"), std::string::npos);
    EXPECT_NE(body.find("http.server.request.duration"), std::string::npos);
    EXPECT_NE(body.find("0.125"), std::string::npos) << body;   // un límite de TUS buckets
    
}
TEST(TelemetryExport, SecondaryKeepsReceivingAfterPrimaryStops) {
    ScopedEnv protocol("OTEL_EXPORTER_OTLP_METRICS_PROTOCOL", "http/json");
    httplib::Server primary;
    httplib::Server secondary;
    std::promise<void> initial_primary;
    std::promise<void> initial_secondary;
    std::promise<void> after_failure;
    std::once_flag primary_seen, secondary_seen, failure_seen;
    primary.Post("/v1/metrics", [&](const httplib::Request& req, httplib::Response& res) {
        if (req.body.find("/before") != std::string::npos) {
            std::call_once(primary_seen, [&] { initial_primary.set_value(); });
        }
        res.set_content("{}", "application/json");
    });
    secondary.Post("/v1/metrics", [&](const httplib::Request& req, httplib::Response& res) {
        if (req.body.find("/before") != std::string::npos) {
            std::call_once(secondary_seen, [&] { initial_secondary.set_value(); });
        }
        if (req.body.find("/after") != std::string::npos) {
            std::call_once(failure_seen, [&] { after_failure.set_value(); });
        }
        res.set_content("{}", "application/json");
    });

    const int first_port = primary.bind_to_any_port("127.0.0.1");
    const int second_port = secondary.bind_to_any_port("127.0.0.1");
    ASSERT_GT(first_port, 0);
    ASSERT_GT(second_port, 0);
    std::thread first_server([&] { primary.listen_after_bind(); });
    std::thread second_server([&] { secondary.listen_after_bind(); });
    constexpr auto timeout = std::chrono::seconds(5);
    {
        Telemetry telemetry(Config{"replica-test", "node-a",
                                   "http://127.0.0.1:" + std::to_string(first_port),
                                   "http://127.0.0.1:" + std::to_string(second_port)});
        telemetry.Http().Record("GET", "/before", 200, 0.05);
        EXPECT_EQ(initial_primary.get_future().wait_for(timeout), std::future_status::ready);
        EXPECT_EQ(initial_secondary.get_future().wait_for(timeout), std::future_status::ready);
        primary.stop();
        first_server.join();

        telemetry.Http().Record("GET", "/after", 200, 0.05);
        EXPECT_EQ(after_failure.get_future().wait_for(timeout), std::future_status::ready);
    }
    secondary.stop();
    second_server.join();
}

namespace {
// traceparent = "00-<trace id: 32 hex>-<span id: 16 hex>-<flags: 2 hex>"
std::string TraceIdOf(const std::string& traceparent) { return traceparent.substr(3, 32); }
std::string SpanIdOf(const std::string& traceparent) { return traceparent.substr(36, 16); }
std::string FlagsOf(const std::string& traceparent) { return traceparent.substr(53, 2); }

constexpr const char* kIncoming = "00-4bf92f3577b34da6a3ce929d0e0e4736-00f067aa0ba902b7-01";
}  // namespace

TEST(TelemetryTraces, ServerSpanContinuesTheIncomingTraceAndReachesTheCollector) {
    ScopedEnv protocol("OTEL_EXPORTER_OTLP_TRACES_PROTOCOL", "http/json");

    httplib::Server collector;
    std::mutex mutex;
    std::string body;
    std::once_flag first_request;
    std::promise<void> received;
    collector.Post("/v1/traces", [&](const httplib::Request& req, httplib::Response& res) {
        std::lock_guard<std::mutex> lock(mutex);
        body += req.body;
        std::call_once(first_request, [&] { received.set_value(); });
        res.set_content("{}", "application/json");
    });
    const int port = collector.bind_to_any_port("127.0.0.1");
    ASSERT_GT(port, 0);
    std::thread server([&] { collector.listen_after_bind(); });

    std::string outgoing;
    {
        Telemetry telemetry(Config{"api-test", "maquina-test",
                                   "http://127.0.0.1:" + std::to_string(port)});
        const ServerSpan span =
            telemetry.Traces().StartServerSpan("GET", "/api/videos/:id", kIncoming);
        outgoing = span.traceparent;
        span.end(503);
        EXPECT_TRUE(telemetry.ForceFlush());
    }

    const bool arrived =
        received.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready;
    collector.stop();
    server.join();

    ASSERT_EQ(outgoing.size(), 55u) << outgoing;
    EXPECT_EQ(TraceIdOf(outgoing), TraceIdOf(kIncoming));   // misma traza
    EXPECT_NE(SpanIdOf(outgoing), SpanIdOf(kIncoming));     // span nuevo, hijo del entrante
    EXPECT_EQ(FlagsOf(outgoing), "01");                     // sigue muestreada

    ASSERT_TRUE(arrived) << "El Collector falso no recibió spans";
    const std::lock_guard<std::mutex> lock(mutex);
    EXPECT_NE(body.find("GET /api/videos/:id"), std::string::npos) << body;
    EXPECT_NE(body.find("maquina-test"), std::string::npos);
    EXPECT_NE(body.find(TraceIdOf(kIncoming)), std::string::npos);
    EXPECT_NE(body.find(SpanIdOf(kIncoming)), std::string::npos);   // el padre quedó anotado
    EXPECT_NE(body.find("503"), std::string::npos);
}

TEST(TelemetryTraces, WithoutIncomingHeaderStartsANewTrace) {
    Telemetry telemetry(Config{"svc", "inst", "http://127.0.0.1:1"});
    const ServerSpan first = telemetry.Traces().StartServerSpan("GET", "/health", "");
    const ServerSpan second = telemetry.Traces().StartServerSpan("GET", "/health", "basura");
    ASSERT_EQ(first.traceparent.size(), 55u);
    ASSERT_EQ(second.traceparent.size(), 55u);
    EXPECT_NE(TraceIdOf(first.traceparent), TraceIdOf(second.traceparent));
    first.end(200);
    second.end(200);
}

TEST(TelemetryTraces, ZeroRatioDropsNewTracesButKeepsThoseAlreadySampled) {
    Config config{"svc", "inst", "http://127.0.0.1:1"};
    config.trace_sample_ratio = 0.0;
    Telemetry telemetry(config);

    const ServerSpan fresh = telemetry.Traces().StartServerSpan("GET", "/health", "");
    const ServerSpan continued = telemetry.Traces().StartServerSpan("GET", "/health", kIncoming);
    EXPECT_EQ(FlagsOf(fresh.traceparent), "00");      // traza nueva: no se guarda
    EXPECT_EQ(FlagsOf(continued.traceparent), "01");  // quien la originó ya decidió guardarla
    fresh.end(200);
    continued.end(200);
}

namespace {
// Collector falso que acumula todo lo que recibe en /v1/metrics.
struct FakeMetricsCollector {
    httplib::Server server;
    std::mutex mutex;
    std::string body;
    std::thread thread;
    int port = 0;

    FakeMetricsCollector() {
        server.Post("/v1/metrics", [this](const httplib::Request& req, httplib::Response& res) {
            std::lock_guard<std::mutex> lock(mutex);
            body += req.body;
            res.set_content("{}", "application/json");
        });
        port = server.bind_to_any_port("127.0.0.1");
        thread = std::thread([this] { server.listen_after_bind(); });
        server.wait_until_ready();
    }
    ~FakeMetricsCollector() {
        server.stop();
        thread.join();
    }
    std::string Endpoint() const { return "http://127.0.0.1:" + std::to_string(port); }
    std::string Body() {
        std::lock_guard<std::mutex> lock(mutex);
        return body;
    }
};
}  // namespace

TEST(TelemetryProcess, ExportsCpuAndMemoryFromTheReader) {
    ScopedEnv protocol("OTEL_EXPORTER_OTLP_METRICS_PROTOCOL", "http/json");
    FakeMetricsCollector collector;
    ASSERT_GT(collector.port, 0);
    {
        Telemetry telemetry(Config{"api-test", "maquina-test", collector.Endpoint()},
                            [] { return ProcessStats{12.5, 4096}; });
        EXPECT_TRUE(telemetry.ForceFlush());
    }
    const std::string body = collector.Body();
    EXPECT_NE(body.find("process.cpu.time"), std::string::npos) << body;
    EXPECT_NE(body.find("process.memory.usage"), std::string::npos) << body;
    EXPECT_NE(body.find("12.5"), std::string::npos) << body;
    EXPECT_NE(body.find("4096"), std::string::npos) << body;
}

TEST(TelemetryProcess, UnavailableValuesAreNotPublished) {
    ScopedEnv protocol("OTEL_EXPORTER_OTLP_METRICS_PROTOCOL", "http/json");
    FakeMetricsCollector collector;
    ASSERT_GT(collector.port, 0);
    int reads = 0;
    {
        Telemetry telemetry(Config{"api-test", "maquina-test", collector.Endpoint()},
                            [&reads] {
                                ++reads;
                                return ProcessStats{-1.0, -1};
                            });
        EXPECT_TRUE(telemetry.ForceFlush());
    }
    EXPECT_GT(reads, 0);   // los callbacks se ejecutaron
    const std::string body = collector.Body();
    EXPECT_EQ(body.find("\"asDouble\":-1"), std::string::npos) << body;
    EXPECT_EQ(body.find("\"asInt\":\"-1\""), std::string::npos) << body;
}
