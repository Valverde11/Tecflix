#pragma once

#include <httplib.h>

#include <chrono>
#include <functional>
#include <mutex>
#include <regex>
#include <string>
#include <unordered_map>
#include <utility>

namespace tecflix::observability {

// Keep Prometheus series bounded: never use raw user/video IDs as a route label.
inline std::string NormalizeRoute(const std::string& path) {
    static const std::regex video_id(R"(/[a-f0-9]{32}(?=/|$))");
    static const std::regex numeric_id(R"(/[0-9]+(?=/|$))");
    static const std::regex segment(R"(/segment_[0-9]{5}\.ts$)");
    if (path.size() > 180 || path.find('?') != std::string::npos) return "/other";
    std::string route = std::regex_replace(path, video_id, "/:id");
    route = std::regex_replace(route, numeric_id, "/:id");
    route = std::regex_replace(route, segment, "/:segment");
    // Only stable, known route families are allowed as labels.
    static const std::regex known(
        R"(^(/health|/api/videos(?:/:id(?:/index\.m3u8|/segments/:segment)?)?|/api/metadata/videos(?:/:id|/usage)?|/api/auth/(?:login|register)|/api/users(?:/:id(?:/quota(?:/usage)?)?)?|/api/users/me|/api/metadata/health)$)");
    return std::regex_match(route, known) ? route : "/other";
}

// The pre-routing hook starts the clock; httplib's logger runs after a response.
// The tracker is deliberately optional and leaves all HTTP route behavior intact.
class HttpMetricsTracker {
public:
    using Recorder = std::function<void(const std::string&, const std::string&, int, double)>;

    // A span opened for one request: its W3C "traceparent" (sent to other services so their
    // spans join the same trace) and the function that closes it with the final status.
    struct Span {
        std::string traceparent;
        std::function<void(int status_code)> end;
    };
    // Receives the method, the normalized route and the incoming "traceparent" header.
    using SpanStarter = std::function<Span(const std::string&, const std::string&,
                                           const std::string&)>;

    explicit HttpMetricsTracker(Recorder recorder, SpanStarter start_span = nullptr)
        : recorder_(std::move(recorder)), start_span_(std::move(start_span)) {}

    void Begin(const httplib::Request& request) {
        InFlight entry{std::chrono::steady_clock::now(), {}};
        if (start_span_) {
            try {
                entry.span = start_span_(request.method, NormalizeRoute(request.path),
                                         request.get_header_value(kTraceParentHeader));
            } catch (...) {
                entry.span = {};  // Without a span the request is still served and measured.
            }
        }
        std::lock_guard<std::mutex> lock(mutex_);
        in_flight_[&request] = std::move(entry);
    }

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
        // Observability must never change the outcome of a business request, and a failing
        // metrics export must not leave the span open (or the other way around).
        try {
            recorder_(request.method, NormalizeRoute(request.path), status, seconds);
        } catch (...) {
            // Ignored on purpose: the metric is lost, the response is not.
        }
        try {
            if (entry.span.end) entry.span.end(status);
        } catch (...) {
            // Ignored on purpose: the span is lost, the response is not.
        }
    }

    // "traceparent" of the span opened for `request`, to forward on outgoing calls made
    // while handling it. Empty when tracing is off or the request is not being tracked.
    std::string TraceParent(const httplib::Request& request) const {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = in_flight_.find(&request);
        return it == in_flight_.end() ? std::string{} : it->second.span.traceparent;
    }

    static constexpr const char* kTraceParentHeader = "traceparent";

private:
    struct InFlight {
        std::chrono::steady_clock::time_point start;
        Span span;
    };

    Recorder recorder_;
    SpanStarter start_span_;
    mutable std::mutex mutex_;
    std::unordered_map<const httplib::Request*, InFlight> in_flight_;
};

}  // namespace tecflix::observability
