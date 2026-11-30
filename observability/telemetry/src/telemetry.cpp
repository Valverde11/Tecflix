#include "tecflix/telemetry/telemetry.hpp"

#include <chrono>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "opentelemetry/common/attribute_value.h"
#include "opentelemetry/context/context.h"
#include "opentelemetry/context/propagation/text_map_propagator.h"
#include "opentelemetry/exporters/otlp/otlp_http_exporter_factory.h"
#include "opentelemetry/exporters/otlp/otlp_http_exporter_options.h"
#include "opentelemetry/exporters/otlp/otlp_http_metric_exporter_factory.h"
#include "opentelemetry/exporters/otlp/otlp_http_metric_exporter_options.h"
#include "opentelemetry/metrics/async_instruments.h"
#include "opentelemetry/metrics/observer_result.h"
#include "opentelemetry/metrics/sync_instruments.h"
#include "opentelemetry/nostd/variant.h"
#include "opentelemetry/nostd/shared_ptr.h"
#include "opentelemetry/nostd/string_view.h"
#include "opentelemetry/sdk/metrics/aggregation/aggregation_config.h"
#include "opentelemetry/sdk/metrics/export/periodic_exporting_metric_reader_factory.h"
#include "opentelemetry/sdk/metrics/export/periodic_exporting_metric_reader_options.h"
#include "opentelemetry/sdk/metrics/instruments.h"
#include "opentelemetry/sdk/metrics/meter_context_factory.h"
#include "opentelemetry/sdk/metrics/meter_provider.h"
#include "opentelemetry/sdk/metrics/meter_provider_factory.h"
#include "opentelemetry/sdk/metrics/view/instrument_selector.h"
#include "opentelemetry/sdk/metrics/view/meter_selector.h"
#include "opentelemetry/sdk/metrics/view/view.h"
#include "opentelemetry/sdk/metrics/view/view_registry.h"
#include "opentelemetry/sdk/resource/resource.h"
#include "opentelemetry/sdk/trace/batch_span_processor_factory.h"
#include "opentelemetry/sdk/trace/batch_span_processor_options.h"
#include "opentelemetry/sdk/trace/samplers/parent_factory.h"
#include "opentelemetry/sdk/trace/samplers/trace_id_ratio_factory.h"
#include "opentelemetry/sdk/trace/tracer_provider.h"
#include "opentelemetry/sdk/trace/tracer_provider_factory.h"
#include "opentelemetry/trace/context.h"
#include "opentelemetry/trace/propagation/http_trace_context.h"
#include "opentelemetry/trace/span_startoptions.h"
#include "opentelemetry/trace/tracer.h"

namespace tecflix::telemetry {
    namespace {
        namespace common = opentelemetry::common;
        namespace metrics_api = opentelemetry::metrics;
        namespace metrics_sdk = opentelemetry::sdk::metrics;
        namespace nostd = opentelemetry::nostd;
        namespace otlp = opentelemetry::exporter::otlp;
        namespace trace_api = opentelemetry::trace;
        namespace trace_sdk = opentelemetry::sdk::trace;

        // Una sola fuente de verdad: el medidor y la "vista" de los buckets DEBEN usar el mismo nombre.
        constexpr const char* kMeterName = "tecflix.telemetry";
        constexpr const char* kMeterVersion = "1.0.0";
        constexpr const char* kDurationName = "http.server.request.duration";

        class OtelHttpMetrics final : public HttpMetrics {
            public:
                explicit OtelHttpMetrics(const std::shared_ptr<metrics_sdk::MeterProvider>& provider) {
                    auto meter = provider->GetMeter(kMeterName, kMeterVersion);
                    request_count_ = meter->CreateUInt64Counter(
                        "tecflix.http.server.requests", "Number of HTTP requests");
                    request_duration_ = meter->CreateDoubleHistogram(
                        kDurationName, "Time spent handling an HTTP request", "s");
                }

                void Record(const std::string& method, const std::string& route,
                            int status_code, double duration_seconds) override {
                    const std::initializer_list<std::pair<nostd::string_view, common::AttributeValue>>
                        attributes = {
                            {"http.request.method", nostd::string_view(method.data(), method.size())},
                            {"http.route", nostd::string_view(route.data(), route.size())},
                            {"http.response.status_code", static_cast<std::int64_t>(status_code)},
                        };
                        request_count_->Add(1, attributes);
                        request_duration_->Record(duration_seconds, attributes, opentelemetry::context::Context{});
                }

            private:
                nostd::shared_ptr<metrics_api::Counter<std::uint64_t>> request_count_;
                nostd::shared_ptr<metrics_api::Histogram<double>> request_duration_;
            };
        
        // CPU y memoria del proceso como instrumentos "observables": el SDK llama a los
        // callbacks en cada exportación (cada segundo) y publica lo que lean en ese momento.
        // En Prometheus quedan como process_cpu_time_seconds_total y
        // process_memory_usage_bytes, con service_name y service_instance_id.
        class OtelProcessMetrics {
            public:
                // reader debe vivir más que este objeto y que el MeterProvider.
                OtelProcessMetrics(const std::shared_ptr<metrics_sdk::MeterProvider>& provider,
                                   ProcessStatsReader* reader)
                    : reader_(reader) {
                    auto meter = provider->GetMeter(kMeterName, kMeterVersion);
                    cpu_ = meter->CreateDoubleObservableCounter(
                        "process.cpu.time", "CPU time used by the process", "s");
                    memory_ = meter->CreateInt64ObservableGauge(
                        "process.memory.usage", "Resident memory of the process", "By");
                    cpu_->AddCallback(&ObserveCpu, reader_);
                    memory_->AddCallback(&ObserveMemory, reader_);
                }

                ~OtelProcessMetrics() {
                    cpu_->RemoveCallback(&ObserveCpu, reader_);
                    memory_->RemoveCallback(&ObserveMemory, reader_);
                }

                OtelProcessMetrics(const OtelProcessMetrics&) = delete;
                OtelProcessMetrics& operator=(const OtelProcessMetrics&) = delete;

            private:
                // Un valor negativo es "no disponible": en esa lectura no se publica nada.
                static void ObserveCpu(metrics_api::ObserverResult result, void* reader) {
                    const ProcessStats stats = (*static_cast<ProcessStatsReader*>(reader))();
                    if (stats.cpu_seconds >= 0.0) {
                        nostd::get<nostd::shared_ptr<metrics_api::ObserverResultT<double>>>(result)
                            ->Observe(stats.cpu_seconds);
                    }
                }

                static void ObserveMemory(metrics_api::ObserverResult result, void* reader) {
                    const ProcessStats stats = (*static_cast<ProcessStatsReader*>(reader))();
                    if (stats.resident_bytes >= 0) {
                        nostd::get<nostd::shared_ptr<metrics_api::ObserverResultT<std::int64_t>>>(result)
                            ->Observe(stats.resident_bytes);
                    }
                }

                ProcessStatsReader* reader_;
                nostd::shared_ptr<metrics_api::ObservableInstrument> cpu_;
                nostd::shared_ptr<metrics_api::ObservableInstrument> memory_;
        };

        // Métricas y trazas llevan la misma identidad, para poder cruzarlas en Grafana.
        opentelemetry::sdk::resource::Resource MakeResource(const Config& config) {
            return opentelemetry::sdk::resource::Resource::Create({
                {"service.name", config.service_name.c_str()},
                {"service.instance.id", config.instance_id.c_str()}
            });
        }

        // URLs a las que se exporta una señal: el Collector principal y, si se configuró
        // uno distinto, el secundario (V2: si se cae una máquina, la otra sigue recibiendo).
        std::vector<std::string> ExportURLs(const Config& config,
                                            std::string (*to_url)(std::string)) {
            std::vector<std::string> urls{to_url(config.otlp_endpoint)};
            if (!config.secondary_otlp_endpoint.empty()) {
                auto secondary = to_url(config.secondary_otlp_endpoint);
                if (secondary != urls.front()) urls.push_back(std::move(secondary));
            }
            return urls;
        }

        // Encabezados W3C Trace Context ("traceparent" y, si hubiera, "tracestate") que el
        // propagador lee y escribe. Los servicios solo reenvían "traceparent".
        class TraceContextCarrier final : public opentelemetry::context::propagation::TextMapCarrier {
            public:
                explicit TraceContextCarrier(const std::string& traceparent = {}) {
                    headers_[kTraceParentHeader] = traceparent;
                }

                nostd::string_view Get(nostd::string_view key) const noexcept override {
                    const auto it = headers_.find(std::string(key.data(), key.size()));
                    return it == headers_.end() ? nostd::string_view{}
                                                : nostd::string_view(it->second);
                }

                void Set(nostd::string_view key, nostd::string_view value) noexcept override {
                    headers_[std::string(key.data(), key.size())] = std::string(value.data(), value.size());
                }

                std::string TraceParent() const {
                    const auto value = Get(kTraceParentHeader);
                    return std::string(value.data(), value.size());
                }

            private:
                static constexpr const char* kTraceParentHeader = "traceparent";
                std::map<std::string, std::string> headers_;
        };

        class OtelHttpTracer final : public HttpTracer {
            public:
                explicit OtelHttpTracer(const std::shared_ptr<trace_sdk::TracerProvider>& provider)
                    : tracer_(provider->GetTracer(kMeterName, kMeterVersion)) {}

                ServerSpan StartServerSpan(const std::string& method, const std::string& route,
                                           const std::string& incoming_traceparent) override {
                    trace_api::propagation::HttpTraceContext propagator;
                    opentelemetry::context::Context empty;
                    const TraceContextCarrier incoming(incoming_traceparent);
                    // Si el encabezado falta o es inválido, el contexto queda sin padre y el
                    // span empieza una traza nueva.
                    trace_api::StartSpanOptions options;
                    options.kind = trace_api::SpanKind::kServer;
                    options.parent = propagator.Extract(incoming, empty);

                    const std::string name = method + " " + route;
                    auto span = tracer_->StartSpan(name, {
                        {"http.request.method", nostd::string_view(method.data(), method.size())},
                        {"http.route", nostd::string_view(route.data(), route.size())},
                    }, options);

                    TraceContextCarrier outgoing;
                    auto with_span = trace_api::SetSpan(empty, span);
                    propagator.Inject(outgoing, with_span);

                    return ServerSpan{outgoing.TraceParent(), [span](int status_code) {
                        span->SetAttribute("http.response.status_code",
                                           static_cast<std::int64_t>(status_code));
                        if (status_code >= 500) {
                            span->SetStatus(trace_api::StatusCode::kError);
                        }
                        span->End();
                    }};
                }

            private:
                nostd::shared_ptr<trace_api::Tracer> tracer_;
        };

        std::shared_ptr<trace_sdk::TracerProvider> StartTraces(const Config& config) {
            std::vector<std::unique_ptr<trace_sdk::SpanProcessor>> processors;
            for (const auto& url : ExportURLs(config, &TracesURL)) {
                otlp::OtlpHttpExporterOptions exporter_options;
                exporter_options.url = url;
                exporter_options.timeout = std::chrono::milliseconds(500);

                // Los spans se juntan y se envían en lote cada segundo, fuera del hilo de la
                // petición. Si la cola se llena (carga extrema), se descartan spans, no peticiones.
                trace_sdk::BatchSpanProcessorOptions batch_options;
                batch_options.max_queue_size = 8192;
                batch_options.schedule_delay_millis = std::chrono::milliseconds(1000);
                processors.push_back(trace_sdk::BatchSpanProcessorFactory::Create(
                    otlp::OtlpHttpExporterFactory::Create(exporter_options), batch_options));
            }

            std::shared_ptr<trace_sdk::Sampler> ratio =
                trace_sdk::TraceIdRatioBasedSamplerFactory::Create(config.trace_sample_ratio);
            auto sampler = trace_sdk::ParentBasedSamplerFactory::Create(ratio);
            auto provider = trace_sdk::TracerProviderFactory::Create(
                std::move(processors), MakeResource(config), std::move(sampler));
            return std::shared_ptr<trace_sdk::TracerProvider>(std::move(provider));
        }

        std::shared_ptr<metrics_sdk::MeterProvider> StartMetrics(const Config& config) {
            auto views = std::make_unique<metrics_sdk::ViewRegistry>();
            auto histogram_config = std::make_shared<metrics_sdk::HistogramAggregationConfig>();
            // Se conservan los límites de la V1 (25 ms - 1 s) para que los paneles y las
            // comparaciones sigan siendo continuos, y se agregan:
            //  - debajo de 25 ms: casi todas las rutas responden en 1-20 ms y antes todas
            //    caían en el primer bucket (p50 = 12.5 ms fijo, por interpolación);
            //  - arriba de 1 s: antes cualquier latencia mayor se reportaba como 1 s.
            histogram_config->boundaries_ = {
                0.0005, 0.001, 0.0025, 0.005, 0.010,
                0.025, 0.050, 0.075, 0.100, 0.125, 0.150, 0.200, 0.300, 0.500, 1.000,
                2.500, 5.000, 10.000};

            views->AddView(
                std::make_unique<metrics_sdk::InstrumentSelector>(
                    metrics_sdk::InstrumentType::kHistogram, kDurationName, "s"),
                std::make_unique<metrics_sdk::MeterSelector>(kMeterName, kMeterVersion, ""),
                std::make_unique<metrics_sdk::View>(
                    kDurationName, "Time spent handling an HTTP request", "s",
                    metrics_sdk::AggregationType::kHistogram, histogram_config)
            );

            auto context = metrics_sdk::MeterContextFactory::Create(std::move(views),
                                                                    MakeResource(config));
            for (const auto& url : ExportURLs(config, &MetricsURL)) {
                otlp::OtlpHttpMetricExporterOptions exporter_options;
                exporter_options.url = url;
                exporter_options.timeout = std::chrono::milliseconds(500);
                auto exporter = otlp::OtlpHttpMetricExporterFactory::Create(exporter_options);

                metrics_sdk::PeriodicExportingMetricReaderOptions reader_options;
                reader_options.export_interval_millis = std::chrono::milliseconds(1000);
                reader_options.export_timeout_millis = std::chrono::milliseconds(500);
                context->AddMetricReader(metrics_sdk::PeriodicExportingMetricReaderFactory::Create(
                    std::move(exporter), reader_options));
            }

            auto provider = metrics_sdk::MeterProviderFactory::Create(std::move(context));
            return std::shared_ptr<metrics_sdk::MeterProvider>(std::move(provider));
        }
    }   // namespace

    // El contenido oculto. Los miembros se destruyen en orden inverso: process_stats va
    // primero porque los callbacks de CPU/memoria lo usan hasta que el MeterProvider se
    // apaga; los providers van antes que los objetos que los usan.
    struct Telemetry::Impl {
        Impl(const Config& config, ProcessStatsReader reader)
            : process_stats(std::move(reader)),
              meter_provider(StartMetrics(config)), tracer_provider(StartTraces(config)),
              http(meter_provider), traces(tracer_provider),
              process(meter_provider, &process_stats) {}
        ProcessStatsReader process_stats;
        std::shared_ptr<metrics_sdk::MeterProvider> meter_provider;
        std::shared_ptr<trace_sdk::TracerProvider> tracer_provider;
        OtelHttpMetrics http;
        OtelHttpTracer traces;
        OtelProcessMetrics process;
    };

    Telemetry::Telemetry(const Config& config) : Telemetry(config, &ReadProcessStats) {}
    Telemetry::Telemetry(const Config& config, ProcessStatsReader process_stats)
        : impl_(std::make_unique<Impl>(config, std::move(process_stats))) {}
    Telemetry::~Telemetry() = default;  // aquí `Impl` ya está completo, por eso va en el .cpp
    HttpMetrics& Telemetry::Http() { return impl_->http; }
    HttpTracer& Telemetry::Traces() { return impl_->traces; }
    bool Telemetry::ForceFlush() {
        // Se intentan las dos aunque una falle.
        const bool metrics_sent = impl_->meter_provider->ForceFlush();
        const bool traces_sent = impl_->tracer_provider->ForceFlush();
        return metrics_sent && traces_sent;
    }
}   // namespace tecflix::telemetry
