// Pruebas del tracker HTTP compartido por users, metadata y streaming. Se compilan en el
// proyecto observability/ (ver su CMakeLists.txt) para no mezclar perfiles de cobertura.
#include "shared/observability/http_metrics.hpp"

#include <gtest/gtest.h>
#include <httplib.h>

#include <stdexcept>
#include <string>
#include <vector>

namespace tecflix::observability {
namespace {

constexpr const char* kIncoming = "00-4bf92f3577b34da6a3ce929d0e0e4736-00f067aa0ba902b7-01";
constexpr const char* kOwnSpan = "00-4bf92f3577b34da6a3ce929d0e0e4736-b7ad6b7169203331-01";
constexpr const char* kVideoPath = "/api/videos/0123456789abcdef0123456789abcdef";

struct Recorded {
  std::string method;
  std::string route;
  int status = 0;
};

httplib::Request MakeRequest(const std::string& method, const std::string& path) {
  httplib::Request request;
  request.method = method;
  request.path = path;
  return request;
}

httplib::Response MakeResponse(int status) {
  httplib::Response response;
  response.status = status;
  return response;
}

TEST(HttpMetricsTracker, OpensASpanWithTheRouteAndTheIncomingTraceParent) {
  std::vector<Recorded> metrics;
  std::vector<std::string> starts;
  std::vector<int> ends;
  HttpMetricsTracker tracker(
      [&](const std::string& method, const std::string& route, int status, double) {
        metrics.push_back({method, route, status});
      },
      [&](const std::string& method, const std::string& route, const std::string& incoming) {
        starts.push_back(method + " " + route + " " + incoming);
        return HttpMetricsTracker::Span{kOwnSpan, [&ends](int status) { ends.push_back(status); }};
      });

  auto request = MakeRequest("GET", kVideoPath);
  request.set_header(HttpMetricsTracker::kTraceParentHeader, kIncoming);
  tracker.Begin(request);
  EXPECT_EQ(tracker.TraceParent(request), kOwnSpan);   // disponible mientras se atiende
  tracker.End(request, MakeResponse(404));

  ASSERT_EQ(starts.size(), 1u);
  EXPECT_EQ(starts[0], std::string("GET /api/videos/:id ") + kIncoming);
  EXPECT_EQ(ends, std::vector<int>{404});
  ASSERT_EQ(metrics.size(), 1u);
  EXPECT_EQ(metrics[0].route, "/api/videos/:id");
  EXPECT_TRUE(tracker.TraceParent(request).empty());   // ya terminó
}

TEST(HttpMetricsTracker, WithoutSpanStarterOnlyRecordsMetrics) {
  int recorded = 0;
  HttpMetricsTracker tracker([&](const std::string&, const std::string&, int, double) {
    ++recorded;
  });
  const auto request = MakeRequest("GET", "/health");
  tracker.Begin(request);
  EXPECT_TRUE(tracker.TraceParent(request).empty());
  tracker.End(request, MakeResponse(200));
  EXPECT_EQ(recorded, 1);
}

TEST(HttpMetricsTracker, AFailingSpanStarterDoesNotStopTheMetrics) {
  std::vector<Recorded> metrics;
  HttpMetricsTracker tracker(
      [&](const std::string& method, const std::string& route, int status, double) {
        metrics.push_back({method, route, status});
      },
      [](const std::string&, const std::string&, const std::string&) -> HttpMetricsTracker::Span {
        throw std::runtime_error("collector caído");
      });
  const auto request = MakeRequest("POST", "/api/auth/login");
  tracker.Begin(request);
  EXPECT_TRUE(tracker.TraceParent(request).empty());
  tracker.End(request, MakeResponse(200));
  ASSERT_EQ(metrics.size(), 1u);
  EXPECT_EQ(metrics[0].route, "/api/auth/login");
}

TEST(HttpMetricsTracker, AFailingRecorderStillClosesTheSpanAndFailuresAreSwallowed) {
  std::vector<int> ends;
  HttpMetricsTracker tracker(
      [](const std::string&, const std::string&, int, double) {
        throw std::runtime_error("métricas caídas");
      },
      [&ends](const std::string&, const std::string&, const std::string&) {
        return HttpMetricsTracker::Span{kOwnSpan, [&ends](int status) {
          ends.push_back(status);
          throw std::runtime_error("trazas caídas");
        }};
      });
  const auto request = MakeRequest("GET", "/health");
  tracker.Begin(request);
  EXPECT_NO_THROW(tracker.End(request, MakeResponse(-1)));
  EXPECT_EQ(ends, std::vector<int>{500});   // sin código válido se anota como 500
}

TEST(HttpMetricsTracker, EndWithoutBeginIsIgnored) {
  int recorded = 0;
  HttpMetricsTracker tracker([&](const std::string&, const std::string&, int, double) {
    ++recorded;
  });
  tracker.End(MakeRequest("GET", "/health"), MakeResponse(200));
  EXPECT_EQ(recorded, 0);
}

}  // namespace
}  // namespace tecflix::observability
