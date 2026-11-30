#include "tecflix/telemetry/telemetry.hpp"

namespace tecflix::telemetry {
struct Telemetry::Impl {
    NoOpHttpMetrics http;
    NoOpHttpTracer traces;
};
Telemetry::Telemetry(const Config&) : impl_(std::make_unique<Impl>()) {}
Telemetry::Telemetry(const Config&, ProcessStatsReader) : impl_(std::make_unique<Impl>()) {}
Telemetry::~Telemetry() = default;
HttpMetrics& Telemetry::Http() { return impl_->http; }
HttpTracer& Telemetry::Traces() { return impl_->traces; }
bool Telemetry::ForceFlush() { return true; }
}  // namespace tecflix::telemetry