#include "tecflix/VideoService.h"
#include "tecflix/QuotaClient.h"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {
using namespace std::chrono_literals;
namespace fs = std::filesystem;

const std::string kSecret = "clave-de-prueba-de-32-bytes-o-mas!!";
const std::string kTokenA =
    "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9."
    "eyJleHAiOjE3MDAwMjg4MDAsInN1YiI6IjEiLCJ1c2VybmFtZSI6IkFuYSJ9."
    "3bAG8dV-pwg02Sq36MVO4fDo_raddet9AwbETXug2HE";
const std::string kTokenB =
    "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9."
    "eyJleHAiOjE3MDAwMjg4MDAsInN1YiI6IjIiLCJ1c2VybmFtZSI6IkJldG8ifQ."
    "QezTDuZFpM0E1sA9eClqHPfWPYWbUy3liX9WwtwC2ns";

void require(bool condition, const std::string& name) {
    if (!condition) throw std::runtime_error(name);
    std::cout << "[OK] " << name << '\n';
}
httplib::Headers bearer(const std::string& token) {
    return {{"Authorization", "Bearer " + token}};
}
int status(const httplib::Result& result) { return result ? result->status : -1; }

struct TempDir {
    fs::path path;
    TempDir() {
        path = fs::temp_directory_path() /
            ("tecflix-quota-integration-" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        fs::create_directories(path);
    }
    ~TempDir() { std::error_code ignored; fs::remove_all(path, ignored); }
};

struct FakeUsers {
    httplib::Server server;
    std::thread worker;
    int port;
    std::mutex mutex;
    std::int64_t used = 0;
    const std::int64_t quota = 10000;
    std::unordered_map<std::string, std::int64_t> operations;
    std::atomic<bool> lose_next_success{false};
    std::atomic<int> reject_with{0};

    FakeUsers() {
        server.Post(R"(/api/users/([0-9]+)/quota/usage)",
            [this](const httplib::Request& req, httplib::Response& res) {
                if (req.get_header_value("X-Service-Token") != "test-service-secret") {
                    res.status = 401;
                    return;
                }
                if (const int rejection = reject_with.load()) {
                    res.status = rejection;
                    return;
                }
                const auto body = nlohmann::json::parse(req.body);
                const auto operation = body.at("operationId").get<std::string>();
                const auto delta = body.at("deltaBytes").get<std::int64_t>();
                std::lock_guard<std::mutex> guard(mutex);
                auto it = operations.find(operation);
                if (it != operations.end() && it->second != delta) {
                    res.status = 409;
                    return;
                }
                if (it == operations.end()) {
                    if ((delta > 0 && delta > quota - used) ||
                        (delta < 0 && -delta > used)) {
                        res.status = 413;
                        return;
                    }
                    used += delta;
                    operations[operation] = delta;
                }
                if (lose_next_success.exchange(false)) {
                    // Users aplicó la cuota, pero a streaming le llega un HTTP 503.
                    res.status = 503;
                    return;
                }
                res.set_content(nlohmann::json{{"usedBytes", used},
                                                 {"quotaBytes", quota}}.dump(),
                                "application/json");
            });
        port = server.bind_to_any_port("127.0.0.1");
        if (port <= 0) throw std::runtime_error("Failed to bind fake users");
        worker = std::thread([this] { server.listen_after_bind(); });
    }
    ~FakeUsers() {
        server.stop();
        if (worker.joinable()) worker.join();
    }
    std::int64_t usage() {
        std::lock_guard<std::mutex> guard(mutex);
        return used;
    }
    std::size_t operation_count() {
        std::lock_guard<std::mutex> guard(mutex);
        return operations.size();
    }
};

struct RunningStreaming {
    httplib::Server server;
    std::thread worker;
    int port;
    explicit RunningStreaming(tecflix::VideoService& videos) {
        videos.register_routes(server);
        port = server.bind_to_any_port("127.0.0.1");
        if (port <= 0) throw std::runtime_error("Failed to bind streaming");
        worker = std::thread([this] { server.listen_after_bind(); });
    }
    ~RunningStreaming() {
        server.stop();
        if (worker.joinable()) worker.join();
    }
};

bool wait_for(httplib::Client& client, const std::string& path,
              const std::string& wanted) {
    for (int i = 0; i < 120; ++i) {
        const auto response = client.Get(path, bearer(kTokenA));
        if (status(response) == 200 &&
            nlohmann::json::parse(response->body).at("status") == wanted) return true;
        std::this_thread::sleep_for(25ms);
    }
    return false;
}
} // namespace

int main() {
    try {
        TempDir temp;
        const auto fake_ffmpeg = temp.path / "fake_ffmpeg.sh";
        {
            std::ofstream script(fake_ffmpeg);
            script << "#!/bin/sh\n"
                   << "for last do :; done\n"
                   << "dir=$(dirname \"$last\")\n"
                   << "printf '#EXTM3U\\n#EXT-X-ENDLIST\\n' > \"$last\"\n";
        }
        fs::permissions(fake_ffmpeg, fs::perms::owner_exec, fs::perm_options::add);
        FakeUsers users;
        const tecflix::auth::JwtValidator validator(kSecret, [] { return 1700000000; });
        auto quota = std::make_shared<tecflix::QuotaClient>(
            "127.0.0.1", users.port, "test-service-secret");
        const auto storage = temp.path / "videos";
        std::string id;
        {
            tecflix::VideoService videos(storage, 1,
                tecflix::FfmpegTranscoder(fake_ffmpeg.string()), validator, quota);
            RunningStreaming running(videos);
            httplib::Client client("127.0.0.1", running.port);
            auto reply = client.Post("/api/videos", bearer(kTokenA),
                                     std::string(5000, 'a'), "application/octet-stream");
            require(status(reply) == 202, "First charged upload accepted");
            id = nlohmann::json::parse(reply->body).at("id").get<std::string>();
            require(wait_for(client, "/api/videos/" + id, "ready"), "Charged video is ready");
            require(users.usage() == 5000, "Exactly 5000 original bytes reserved");
        }
        {
            tecflix::VideoService videos(storage, 1,
                tecflix::FfmpegTranscoder(fake_ffmpeg.string()), validator, quota);
            RunningStreaming running(videos);
            httplib::Client client("127.0.0.1", running.port);
            require(status(client.Get("/api/videos/" + id, bearer(kTokenA))) == 200,
                    "Owner can view video after restart");
            require(status(client.Get("/api/videos/" + id, bearer(kTokenB))) == 403,
                    "Other user remains forbidden after restart");
            require(users.usage() == 5000 && users.operation_count() == 1,
                    "Restart does not charge again");
            const auto denied = client.Post("/api/videos", bearer(kTokenA),
                std::string(6000, 'x'), "application/octet-stream");
            require(status(denied) == 413, "Exceeded quota rejected");
            require(users.usage() == 5000, "Quota rejection did not change usage");
            for (const auto& [code, error] : std::vector<std::pair<int, std::string>>{
                     {401, "quota_service_unauthorized"}, {409, "quota_operation_conflict"},
                     {422, "quota_service_rejected"}}) {
                users.reject_with = code;
                const auto rejected = client.Post("/api/videos", bearer(kTokenA), "data",
                                                  "application/octet-stream");
                require(status(rejected) == 502 &&
                            nlohmann::json::parse(rejected->body).at("error") == error,
                        "Permanent reservation error " + error);
            }
            users.reject_with = 0;
            users.lose_next_success = true;
            auto uncertain = client.Post("/api/videos", bearer(kTokenA),
                std::string(1000, 'y'), "application/octet-stream");
            require(status(uncertain) == 503, "Lost success response produces HTTP 503");
            const auto pending_id = nlohmann::json::parse(uncertain->body).at("id")
                .get<std::string>();
            require(users.usage() == 6000, "User-service committed despite HTTP 503");
            id = pending_id;
        }
        {
            tecflix::VideoService videos(storage, 1,
                tecflix::FfmpegTranscoder(fake_ffmpeg.string()), validator, quota);
            RunningStreaming running(videos);
            httplib::Client client("127.0.0.1", running.port);
            require(wait_for(client, "/api/videos/" + id, "ready"),
                    "Pending quota reconciled and upload processed on restart");
            require(users.usage() == 6000 && users.operation_count() == 2,
                    "Recovery reused operationId without duplicate charge");
            // La próxima transcodificación falla: debe devolver los bytes cobrados.
            {
                std::ofstream script(fake_ffmpeg, std::ios::trunc);
                script << "#!/bin/sh\nexit 1\n";
            }
            auto failed_upload = client.Post("/api/videos", bearer(kTokenA),
                std::string(1000, 'z'), "application/octet-stream");
            require(status(failed_upload) == 202, "Failed transcode is initially accepted");
            const auto failed_id = nlohmann::json::parse(failed_upload->body)
                .at("id").get<std::string>();
            require(wait_for(client, "/api/videos/" + failed_id, "failed"),
                    "Transcode failure is persisted");
            bool restored = false;
            for (int i = 0; i < 120; ++i) {
                if (users.usage() == 6000) { restored = true; break; }
                std::this_thread::sleep_for(25ms);
            }
            require(restored && users.operation_count() == 4,
                    "Transcode failure releases bytes with independent operationId");
        }
        {
            tecflix::VideoService videos(storage, 1,
                tecflix::FfmpegTranscoder(fake_ffmpeg.string()), validator, quota);
            require(users.usage() == 6000 && users.operation_count() == 4,
                    "Restart does not repeat committed reserve or release");
        }
        // El borrado usa exactamente el mismo contrato de cuota que la subida.
        {
            TempDir deletion_temp;
            const auto delete_ffmpeg = deletion_temp.path / "fake_ffmpeg_delete.sh";
            {
                std::ofstream script(delete_ffmpeg);
                script << "#!/bin/sh\nfor last do :; done\n"
                       << "printf '#EXTM3U\\n#EXT-X-ENDLIST\\n' > \"$last\"\n";
            }
            fs::permissions(delete_ffmpeg, fs::perms::owner_exec, fs::perm_options::add);
            FakeUsers delete_users;
            auto delete_quota = std::make_shared<tecflix::QuotaClient>(
                "127.0.0.1", delete_users.port, "test-service-secret");
            const auto delete_storage = deletion_temp.path / "videos";
            const auto delete_transcoder = tecflix::FfmpegTranscoder(delete_ffmpeg.string());
            std::string retry_id;
            {
                tecflix::VideoService videos(delete_storage, 1, delete_transcoder,
                    validator, delete_quota);
                RunningStreaming running(videos);
                httplib::Client client("127.0.0.1", running.port);
                const auto first = client.Post("/api/videos", bearer(kTokenA),
                    std::string(1000, '1'), "application/octet-stream");
                require(status(first) == 202, "Upload for deletion accepted");
                const auto first_id = nlohmann::json::parse(first->body).at("id").get<std::string>();
                require(wait_for(client, "/api/videos/" + first_id, "ready"),
                    "Deletion candidate is ready");
                require(status(client.Delete("/api/videos/" + first_id, bearer(kTokenB))) == 403,
                    "Another user cannot delete video");
                require(status(client.Delete("/api/videos/" + first_id)) == 401,
                    "Anonymous user cannot delete video");
                require(delete_users.usage() == 1000, "Forbidden requests did not release quota");
                require(status(client.Delete("/api/videos/" + first_id, bearer(kTokenA))) == 204,
                    "Owner DELETE completes");
                require(delete_users.usage() == 0 && delete_users.operation_count() == 2,
                    "Owner DELETE releases exactly once");
                require(status(client.Get("/api/videos/" + first_id, bearer(kTokenA))) == 404,
                    "Deleted video is not accessible");
                require(status(client.Delete("/api/videos/" + first_id, bearer(kTokenA))) == 404,
                    "Repeated DELETE does not charge or release");
                require(!fs::exists(delete_storage / first_id),
                    "Deletion removes files and record");
                const auto next = client.Post("/api/videos", bearer(kTokenA),
                    std::string(700, '2'), "application/octet-stream");
                require(status(next) == 202, "Second deletion candidate uploaded");
                retry_id = nlohmann::json::parse(next->body).at("id").get<std::string>();
                require(wait_for(client, "/api/videos/" + retry_id, "ready"),
                    "Second deletion candidate is ready");
                delete_users.lose_next_success = true;
                require(status(client.Delete("/api/videos/" + retry_id, bearer(kTokenA))) == 202,
                    "Lost release response keeps deletion pending");
                require(delete_users.usage() == 0, "Users committed release before reply loss");
                require(status(client.Get("/api/videos/" + retry_id, bearer(kTokenA))) == 404,
                    "Deletion pending cannot serve video");
            }
            {
                tecflix::VideoService videos(delete_storage, 1, delete_transcoder,
                    validator, delete_quota);
                RunningStreaming running(videos);
                httplib::Client client("127.0.0.1", running.port);
                require(status(client.Get("/api/videos/" + retry_id, bearer(kTokenA))) == 404,
                    "Deletion remains hidden after restart");
                require(!fs::exists(delete_storage / retry_id),
                    "Restart finishes pending deletion");
                require(delete_users.usage() == 0 && delete_users.operation_count() == 4,
                    "Recovery retries same release id, never twice");
            }
        }
        // Una reserva en duda debe recuperarse sin reiniciar streaming: perder una
        // respuesta exitosa no prueba que la cuota se haya rechazado.
        {
            TempDir live_temp;
            const auto ffmpeg = live_temp.path / "fake_ffmpeg_live.sh";
            {
                std::ofstream script(ffmpeg);
                script << "#!/bin/sh\nfor last do :; done\n"
                       << "printf '#EXTM3U\\n#EXT-X-ENDLIST\\n' > \"$last\"\n";
            }
            fs::permissions(ffmpeg, fs::perms::owner_exec, fs::perm_options::add);
            FakeUsers live_users;
            auto live_quota = std::make_shared<tecflix::QuotaClient>(
                "127.0.0.1", live_users.port, "test-service-secret");
            tecflix::VideoService videos(live_temp.path / "videos", 1,
                tecflix::FfmpegTranscoder(ffmpeg.string()), validator, live_quota);
            RunningStreaming running(videos);
            httplib::Client client("127.0.0.1", running.port);
            live_users.lose_next_success = true;
            const auto uncertain = client.Post("/api/videos", bearer(kTokenA),
                std::string(800, 'r'), "application/octet-stream");
            require(status(uncertain) == 503,
                "Lost quota response initially returns 503");
            const auto live_id = nlohmann::json::parse(uncertain->body)
                .at("id").get<std::string>();
            require(wait_for(client, "/api/videos/" + live_id, "ready"),
                "Pending reservation recovers online, no restart needed");
            require(live_users.usage() == 800 && live_users.operation_count() == 1,
                "Online reservation recovery reuses one operation ID");
            live_users.lose_next_success = true;
            const auto deletion = client.Delete("/api/videos/" + live_id, bearer(kTokenA));
            require(status(deletion) == 202,
                "Lost quota release leaves DELETE pending");
            bool removed = false;
            for (int i = 0; i < 200; ++i) {
                if (!fs::exists(live_temp.path / "videos" / live_id)) {
                    removed = true;
                    break;
                }
                std::this_thread::sleep_for(25ms);
            }
            require(removed, "Pending deletion finishes online without restart");
            require(live_users.usage() == 0 && live_users.operation_count() == 2,
                "Online deletion recovery does not double-release quota");
        }
        {
            TempDir recovery;
            FakeUsers charged;
            auto client = std::make_shared<tecflix::QuotaClient>(
                "127.0.0.1", charged.port, "test-service-secret");
            const auto root = recovery.path / "videos";
            tecflix::UploadRecordStore journal(root);
            const std::string missing(32, 'a');
            const std::string failed(32, 'b');
            const std::string rejected(32, 'c');
            for (const auto& [id, state] : std::vector<std::pair<std::string, std::string>>{
                     {missing, "processing"}, {failed, "failed"}, {rejected, "queued"}}) {
                fs::create_directory(root / id);
                journal.Save({id, 1, 10, state, "video-" + id + "-reserve",
                              id == rejected ? "pending" : "applied"});
                if (id != rejected) {
                    require(client->Apply(1, "video-" + id + "-reserve", 10).outcome ==
                                tecflix::QuotaClient::Outcome::applied, "Seed a previously charged upload");
                }
            }
            {
                // Rechaza reservas pendientes, pero deja devolver lo que ya se había cobrado.
                tecflix::VideoService videos(root, 1, tecflix::FfmpegTranscoder("/nonexistent"),
                                            validator, client);
                require(charged.usage() == 0, "Missing sources are compensated on restart");
            }
            for (const auto& record : journal.LoadAll()) {
                require(record.status == "failed" && record.quota_state == "released",
                        "Recovered missing-source records are failed, with quota released");
            }
            fs::create_directory(root / rejected);
            journal.Save({rejected, 1, 10, "queued", "video-" + rejected + "-reserve", "pending"});
            charged.reject_with = 409;
            {
                tecflix::VideoService videos(root, 0, tecflix::FfmpegTranscoder("/nonexistent"),
                                            validator, client);
            }
            for (const auto& record : journal.LoadAll()) {
                if (record.video_id == rejected) {
                    require(record.status == "failed" && record.quota_state == "denied",
                            "Permanent recovery rejection is persisted");
                }
            }
        }
        for (bool charging : {false, true}) {
            TempDir saturated;
            FakeUsers users_for_queue;
            std::shared_ptr<tecflix::QuotaClient> queue_quota;
            if (charging) {
                queue_quota = std::make_shared<tecflix::QuotaClient>(
                    "127.0.0.1", users_for_queue.port, "test-service-secret");
            }
            // Con los trabajadores en pausa, llenar la cola es determinista.
            tecflix::VideoService videos(saturated.path, 0, tecflix::FfmpegTranscoder("/nonexistent"),
                                         validator, queue_quota);
            RunningStreaming running(videos);
            httplib::Client client("127.0.0.1", running.port);
            for (int job = 0; job < 32; ++job) {
                require(status(client.Post("/api/videos", bearer(kTokenA), "x",
                                           "application/octet-stream")) == 202, "Queue accepts capacity");
            }
            auto rejected = client.Post("/api/videos", bearer(kTokenA), "x",
                                        "application/octet-stream");
            require(status(rejected) == 503 &&
                        nlohmann::json::parse(rejected->body).at("error") == "transcoding_queue_full",
                    "Full queue rejects an upload");
            auto records = tecflix::UploadRecordStore(saturated.path).LoadAll();
            require(records.size() == (charging ? 33 : 32),
                    "Only a charged rejection keeps its compensation record");
            if (charging) require(users_for_queue.usage() == 32, "Rejected charge was refunded");
        }
        std::cout << "StreamingQuotaIntegration passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "[FAIL] " << error.what() << '\n';
        return 1;
    }
}
