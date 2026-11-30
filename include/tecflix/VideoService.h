#pragma once

#include "tecflix/FfmpegTranscoder.h"
#include "tecflix/UploadRecordStore.h"
#include "tecflix/QuotaClient.h"
#include <tecflix/auth/jwt_validator.hpp>

#include <httplib.h>

#include <chrono>
#include <condition_variable>
#include <functional>
#include <cstdint>
#include <cstddef>
#include <deque>
#include <filesystem>
#include <mutex>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "shared/observability/http_metrics.hpp"
namespace tecflix {

enum class JobStatus { queued, processing, ready, failed };

class VideoService {
public:
    VideoService(std::filesystem::path storage_directory,
                 std::size_t worker_count,
                 FfmpegTranscoder transcoder,
                 const tecflix::auth::JwtValidator& validator,
                 std::shared_ptr<const QuotaClient> quota_client = nullptr,
                 std::string metadata_host = "", int metadata_port = 0,
                 std::chrono::milliseconds metadata_cache_ttl = std::chrono::milliseconds::zero());
    ~VideoService();

    VideoService(const VideoService&) = delete;
    VideoService& operator=(const VideoService&) = delete;

    void register_routes(httplib::Server& server, std::string cors_origin = {});
    using MetricsCallback = std::function<void(const std::string&, const std::string&, int, double)>;
    using SpanStarter = tecflix::observability::HttpMetricsTracker::SpanStarter;
    // start_span es opcional: si se da, cada petición abre además un span de la traza y
    // la consulta a metadata se reenvía con su traceparent (queda como hija en la traza).
    void EnableMetrics(MetricsCallback callback, SpanStarter start_span = nullptr);

private:
    void upload(const httplib::Request& request,
                httplib::Response& response,
                const httplib::ContentReader& read_body);
    std::optional<tecflix::auth::JwtClaims> authenticate(
        const httplib::Request& request, httplib::Response& response) const;
    bool authorize_video(const httplib::Request& request,
                         httplib::Response& response,
                         const std::string& video_id) const;
    std::optional<bool> cached_visibility(const std::string& video_id) const;
    void remember_visibility(const std::string& video_id, bool is_public) const;
    void stream_segment(const std::filesystem::path& path,
                        httplib::Response& response) const;
    void worker_loop();
    bool enqueue(const std::string& video_id);
    std::optional<JobStatus> find_status(const std::string& video_id) const;
    void set_status(const std::string& video_id, JobStatus status);
    void release_quota(const std::string& video_id);
    void retry_pending_reservation(const std::string& video_id);
    void retry_loop();
    bool finalize_deletion(const std::string& video_id);
    void delete_video(const httplib::Request& request, httplib::Response& response,
                      const std::string& video_id);
    void save_record(const UploadRecord& record);
    static void error(httplib::Response& response, int code, const char* message);

    std::shared_ptr<tecflix::observability::HttpMetricsTracker> metrics_tracker_;
    std::filesystem::path storage_directory_;
    FfmpegTranscoder transcoder_;
    UploadRecordStore record_store_;
    std::shared_ptr<const QuotaClient> quota_client_;
    std::string metadata_host_;
    int metadata_port_ = 0;
    // Visibilidad confirmada por metadata, por video, durante metadata_cache_ttl_
    // (cero = sin caché). Solo guarda respuestas 200 cuyo owner coincide.
    struct CachedVisibility {
        bool is_public = false;
        std::chrono::steady_clock::time_point expires_at;
    };
    std::chrono::milliseconds metadata_cache_ttl_{0};
    mutable std::mutex metadata_cache_mutex_;
    mutable std::unordered_map<std::string, CachedVisibility> metadata_cache_;
    std::unordered_map<std::string, UploadRecord> records_;
    const tecflix::auth::JwtValidator& validator_;
    mutable std::mutex status_mutex_;
    std::mutex deletion_mutex_;
    std::mutex quota_action_mutex_;
    std::mutex retry_mutex_;
    std::condition_variable retry_ready_;
    bool stop_retry_ = false;
    std::thread retry_thread_;
    std::unordered_map<std::string, JobStatus> statuses_;
    std::unordered_map<std::string, std::uint64_t> owners_;
    std::mutex queue_mutex_;
    std::condition_variable queue_ready_;
    std::deque<std::string> jobs_;
    bool stopping_ = false;
    std::vector<std::thread> workers_;
};

}
