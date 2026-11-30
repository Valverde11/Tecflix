#include "tecflix/loadtest/comparison.hpp"
#include "tecflix/loadtest/report.hpp"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <atomic>
#include <chrono>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

namespace {

using nlohmann::json;
constexpr const char* kVideoId = "0123456789abcdef0123456789abcdef";
int failures = 0;

void Check(bool condition, const char* description) {
    if (!condition) {
        ++failures;
        std::cerr << "FALLO: " << description << '\n';
    }
}

void CheckThrowsMessage(const std::function<void()>& action,
                        const std::string& expected,
                        const char* description) {
    try {
        action();
        Check(false, description);
    } catch (const std::exception& error) {
        Check(error.what() == expected, description);
    }
}

class TestServer {
public:
    explicit TestServer(httplib::Server& server) : server_(server) {
        port_ = server_.bind_to_any_port("127.0.0.1");
        if (port_ <= 0) throw std::runtime_error("No se pudo reservar puerto de prueba");
        thread_ = std::thread([this] { server_.listen_after_bind(); });
        server_.wait_until_ready();
    }

    ~TestServer() { Stop(); }

    void Stop() {
        server_.stop();
        if (thread_.joinable()) thread_.join();
    }

    int Port() const noexcept { return port_; }

    TestServer(const TestServer&) = delete;
    TestServer& operator=(const TestServer&) = delete;

private:
    httplib::Server& server_;
    std::thread thread_;
    int port_ = 0;
};

httplib::Headers ExpectedAuth() {
    return {{"Authorization", "Bearer test-token"}};
}

httplib::Response& JsonResponse(httplib::Response& response, int status,
                                const json& body) {
    response.status = status;
    response.set_content(body.dump(), "application/json");
    return response;
}

struct FakeTecflix {
    std::atomic<std::uint64_t> login_requests{0};
    std::atomic<bool> reject_logins{false};
    std::string login_token = "test-token";
    json login_user_id = 42;
    int metadata_list_status = 200;
    int metadata_detail_status = 200;
    int streaming_status = 200;
    std::string streaming_body = R"({"status":"ready"})";
    int manifest_status = 200;
    std::string manifest_body =
        "#EXTM3U\n#EXTINF:1,\nsegments/segment_00000.ts\n#EXT-X-ENDLIST\n";
    std::atomic<int> users_me_delay_ms{0};
    std::atomic<int> quota_delay_ms{0};
    std::atomic<int> metadata_list_delay_ms{0};
    std::atomic<int> metadata_detail_delay_ms{0};
    std::atomic<int> streaming_status_delay_ms{0};
    std::atomic<int> manifest_delay_ms{0};
    httplib::Server users;
    httplib::Server metadata;
    httplib::Server streaming;
    TestServer users_server;
    TestServer metadata_server;
    TestServer streaming_server;

    FakeTecflix()
        : users_server(ConfigureUsers()),
          metadata_server(ConfigureMetadata()),
          streaming_server(ConfigureStreaming()) {}

    httplib::Server& ConfigureUsers() {
        users.Post("/api/auth/login", [this](const httplib::Request&,
                                             httplib::Response& response) {
            ++login_requests;
            if (reject_logins.load()) {
                JsonResponse(response, 503, {{"error", "overloaded"}});
                return;
            }
            JsonResponse(response, 200,
                         {{"token", login_token},
                          {"user", {{"id", login_user_id}}}});
        });
        users.Get("/api/users/me", [this](const httplib::Request& request,
                                          httplib::Response& response) {
            std::this_thread::sleep_for(
                std::chrono::milliseconds(users_me_delay_ms.load()));
            JsonResponse(response,
                         request.get_header_value("Authorization") ==
                                 "Bearer test-token"
                             ? 200
                             : 401,
                         {{"id", 42}});
        });
        users.Get("/api/users/42/quota",
                  [this](const httplib::Request&, httplib::Response& response) {
                      std::this_thread::sleep_for(
                          std::chrono::milliseconds(quota_delay_ms.load()));
                      JsonResponse(response, 200,
                                   {{"quotaBytes", 1000}, {"usedBytes", 10}});
                  });
        return users;
    }

    httplib::Server& ConfigureMetadata() {
        metadata.Get("/api/metadata/videos",
                     [this](const httplib::Request&, httplib::Response& response) {
                         std::this_thread::sleep_for(std::chrono::milliseconds(
                             metadata_list_delay_ms.load()));
                         JsonResponse(response, metadata_list_status,
                                      {{"items", json::array()}});
                     });
        metadata.Get(R"(/api/metadata/videos/[a-f0-9]{32})",
                     [this](const httplib::Request&, httplib::Response& response) {
                         std::this_thread::sleep_for(std::chrono::milliseconds(
                             metadata_detail_delay_ms.load()));
                         JsonResponse(response, metadata_detail_status,
                                      {{"id", kVideoId}});
                     });
        return metadata;
    }

    httplib::Server& ConfigureStreaming() {
        streaming.Get(R"(/api/videos/[a-f0-9]{32})",
                      [this](const httplib::Request&, httplib::Response& response) {
                          std::this_thread::sleep_for(std::chrono::milliseconds(
                              streaming_status_delay_ms.load()));
                          response.status = streaming_status;
                          response.set_content(streaming_body, "application/json");
                      });
        streaming.Get(R"(/api/videos/[a-f0-9]{32}/index\.m3u8)",
                      [this](const httplib::Request&, httplib::Response& response) {
                          std::this_thread::sleep_for(
                              std::chrono::milliseconds(manifest_delay_ms.load()));
                          response.status = manifest_status;
                          response.set_content(manifest_body,
                                               "application/vnd.apple.mpegurl");
                      });
        streaming.Get(
            R"(/api/videos/[a-f0-9]{32}/segments/segment_[0-9]{5}\.ts)",
            [](const httplib::Request&, httplib::Response& response) {
                response.status = 200;
                response.set_content("test-segment", "video/mp2t");
            });
        return streaming;
    }

    tecflix::loadtest::WorkloadConfig ReadOnlyConfig() const {
        using tecflix::loadtest::ParseTarget;
        return {ParseTarget("http://127.0.0.1:" +
                            std::to_string(users_server.Port())),
                ParseTarget("http://127.0.0.1:" +
                            std::to_string(metadata_server.Port())),
                ParseTarget("http://127.0.0.1:" +
                            std::to_string(streaming_server.Port())),
                "test-user", "test-password", kVideoId,
                tecflix::loadtest::Scenario::read_only_journey};
    }
};

void TestReadOnlyJourneyExercisesFunctionalRoutes() {
    FakeTecflix services;
    const tecflix::loadtest::WorkloadRunner runner;
    const auto result =
        runner.Run(services.ReadOnlyConfig(), {1, std::chrono::seconds(1)});

    Check(result.completed_iterations > 0,
          "el recorrido completa iteraciones concurrentes");
    Check(services.login_requests == 1,
          "autentica una vez antes de medir el recorrido read-only");
    Check(result.routes.count("GET /api/users/me") == 1,
          "mide el endpoint de perfil");
    Check(result.routes.count("GET /api/users/:id/quota") == 1,
          "mide el endpoint de cuota");
    Check(result.routes.count("GET /api/metadata/videos") == 1,
          "mide el catálogo");
    Check(result.routes.count("GET /api/metadata/videos/:id") == 1,
          "mide el detalle de metadata");
    Check(result.routes.count("GET /api/videos/:id") == 1,
          "mide el estado del streaming");
    Check(result.routes.count("GET /api/videos/:id/index.m3u8") == 1,
          "mide el manifiesto HLS");
    Check(result.routes.count("GET /api/videos/:id/segments/:segment") == 1,
          "mide la entrega del segmento HLS");
    for (const auto& entry : result.routes) {
        Check(entry.second.failures == 0,
              "servicios simulados responden correctamente");
    }
}

// Puerto local sin nadie escuchando: conectarse ahí falla de inmediato.
int ClosedPort() {
    httplib::Server probe;
    return probe.bind_to_any_port("127.0.0.1");  // nunca llama a listen()
}

void TestLoginWithoutResponseIsRecordedAsFailure() {
    // Petición sin respuesta (código 0). Antes este caso solo se probaba si, por azar, una
    // petición quedaba cortada al apagarse el servidor de prueba, y la cobertura de ramas
    // del CI subía o bajaba según el momento exacto del apagado.
    FakeTecflix services;
    auto config = services.ReadOnlyConfig();
    config.scenario = tecflix::loadtest::Scenario::login;
    config.users = tecflix::loadtest::ParseTarget(
        "http://127.0.0.1:" + std::to_string(ClosedPort()));
    const auto result =
        tecflix::loadtest::WorkloadRunner().Run(config, {1, std::chrono::seconds(1)});

    const auto login = result.routes.find("POST /api/auth/login");
    Check(login != result.routes.end() && login->second.requests > 0 &&
              login->second.failures == login->second.requests,
          "cuenta como fallo cada login sin respuesta");
    Check(login != result.routes.end() && login->second.status_codes.count(0) == 1,
          "anota el login sin respuesta con código 0");
}

void TestLoginScenarioMeasuresAuthenticationRequests() {
    FakeTecflix services;
    auto config = services.ReadOnlyConfig();
    config.scenario = tecflix::loadtest::Scenario::login;
    const tecflix::loadtest::WorkloadRunner runner;
    const auto result =
        runner.Run(config, {2, std::chrono::seconds(1)});

    const auto login = result.routes.find("POST /api/auth/login");
    Check(login != result.routes.end(), "mide solicitudes de login");
    Check(login != result.routes.end() && login->second.requests > 0,
          "genera login con más de un usuario concurrente");
    Check(services.login_requests > 0,
          "envía solicitudes de autenticación al servicio");
}

void TestJourneyRejectsInvalidVideoIdBeforeNetworkCalls() {
    FakeTecflix services;
    auto config = services.ReadOnlyConfig();
    config.video_id = "../not-a-video";
    CheckThrowsMessage(
        [&] {
            tecflix::loadtest::WorkloadRunner().Run(
                config, {1, std::chrono::seconds(1)});
        },
        "LOADTEST_VIDEO_ID debe tener 32 caracteres hexadecimales en minúscula",
        "rechaza video ID malformado con el mensaje esperado");
    Check(services.login_requests == 0,
          "no contacta servicios con configuración inválida");
}

void TestRunnerRejectsInvalidConfigurationBeforeNetworkCalls() {
    FakeTecflix services;
    auto config = services.ReadOnlyConfig();
    config.metadata.reset();
    CheckThrowsMessage(
        [&] {
            tecflix::loadtest::WorkloadRunner().Run(
                config, {1, std::chrono::seconds(1)});
        },
        "El recorrido read-only requiere URLs de metadata y streaming",
        "informa metadata ausente");
    Check(services.login_requests == 0,
          "rechaza la configuración read-only antes de autenticar");

    config = services.ReadOnlyConfig();
    config.streaming.reset();
    CheckThrowsMessage(
        [&] {
            tecflix::loadtest::WorkloadRunner().Run(
                config, {1, std::chrono::seconds(1)});
        },
        "El recorrido read-only requiere URLs de metadata y streaming",
        "informa streaming ausente");

    config = services.ReadOnlyConfig();
    config.username.clear();
    CheckThrowsMessage(
        [&] {
            tecflix::loadtest::WorkloadRunner().Run(
                config, {1, std::chrono::seconds(1)});
        },
        "Se requieren credenciales de una cuenta de prueba",
        "informa credenciales vacías");

    config = services.ReadOnlyConfig();
    CheckThrowsMessage(
        [&] {
            tecflix::loadtest::WorkloadRunner().Run(
                config, {0, std::chrono::seconds(1)});
        },
        "La etapa tiene concurrencia o duración fuera de rango",
        "informa etapa con cero usuarios virtuales");
    Check(services.login_requests == 0,
          "rechaza la etapa inválida antes de iniciar llamadas");
}

void TestReadOnlyJourneyRejectsFailedPreparationLogin() {
    FakeTecflix services;
    services.reject_logins = true;
    CheckThrowsMessage(
        [&] {
            tecflix::loadtest::WorkloadRunner().Run(
                services.ReadOnlyConfig(), {1, std::chrono::seconds(1)});
        },
        "Falló el login de preparación (HTTP 503)",
        "informa estado HTTP del login de preparación");
    Check(services.login_requests == 1,
          "intenta una sola autenticación de preparación");

    FakeTecflix no_response;
    no_response.users_server.Stop();
    CheckThrowsMessage(
        [&] {
            tecflix::loadtest::WorkloadRunner().Run(
                no_response.ReadOnlyConfig(), {1, std::chrono::seconds(1)});
        },
        "Falló el login de preparación (HTTP sin respuesta)",
        "informa ausencia de respuesta en login de preparación");
}

void TestPreparationLoginRejectsInvalidTokenAndUserId() {
    FakeTecflix services;
    services.login_token.clear();
    CheckThrowsMessage(
        [&] {
            tecflix::loadtest::WorkloadRunner().Run(
                services.ReadOnlyConfig(), {1, std::chrono::seconds(1)});
        },
        "La respuesta de login no contiene token e id de usuario válidos",
        "rechaza token vacío");

    FakeTecflix invalid_id_services;
    invalid_id_services.login_user_id = -1;
    CheckThrowsMessage(
        [&] {
            tecflix::loadtest::WorkloadRunner().Run(
                invalid_id_services.ReadOnlyConfig(),
                {1, std::chrono::seconds(1)});
        },
        "La respuesta de login no contiene token e id de usuario válidos",
        "rechaza ID de usuario negativo");
}

void TestJourneyRecordsInvalidStatusesAndPlaylists() {
    FakeTecflix services;
    services.metadata_list_status = 503;
    services.streaming_status = 503;
    const auto status_result = tecflix::loadtest::WorkloadRunner().Run(
        services.ReadOnlyConfig(), {1, std::chrono::seconds(1)});
    Check(status_result.routes.at("GET /api/metadata/videos").failures > 0,
          "cuenta estado HTTP no exitoso de metadata");
    Check(status_result.routes.at("GET /api/videos/:id").failures > 0,
          "cuenta estado HTTP no exitoso de streaming");

    FakeTecflix invalid_json;
    invalid_json.streaming_body = "not-json";
    const auto invalid_status = tecflix::loadtest::WorkloadRunner().Run(
        invalid_json.ReadOnlyConfig(), {1, std::chrono::seconds(1)});
    Check(invalid_status.routes.at("GET /api/videos/:id").failures > 0,
          "cuenta JSON inválido en la respuesta de estado");

    FakeTecflix failed_manifest;
    failed_manifest.manifest_status = 503;
    const auto failed_manifest_result = tecflix::loadtest::WorkloadRunner().Run(
        failed_manifest.ReadOnlyConfig(), {1, std::chrono::seconds(1)});
    Check(failed_manifest_result.routes
                  .at("GET /api/videos/:id/index.m3u8").failures > 0,
          "cuenta manifiesto con HTTP 503");
    Check(failed_manifest_result.routes.count(
              "GET /api/videos/:id/segments/:segment") == 0,
          "no solicita segmento tras respuesta de manifiesto no exitosa");

    FakeTecflix missing_segment;
    missing_segment.manifest_body = "#EXTM3U\n#EXT-X-ENDLIST\n";
    const auto missing_segment_result = tecflix::loadtest::WorkloadRunner().Run(
        missing_segment.ReadOnlyConfig(), {1, std::chrono::seconds(1)});
    Check(missing_segment_result.routes
                  .at("GET /api/videos/:id/index.m3u8").failures > 0,
          "cuenta manifiesto que no contiene segmento");
    Check(missing_segment_result.routes.count(
              "GET /api/videos/:id/segments/:segment") == 0,
          "no solicita segmento ausente del manifiesto");

    FakeTecflix crlf_playlist;
    crlf_playlist.manifest_body =
        "#EXTM3U\r\n#EXTINF:1,\r\nsegments/segment_00001.ts\r\n";
    const auto crlf_result = tecflix::loadtest::WorkloadRunner().Run(
        crlf_playlist.ReadOnlyConfig(), {1, std::chrono::seconds(1)});
    Check(crlf_result.routes.count(
              "GET /api/videos/:id/segments/:segment") == 1,
          "encuentra segmento terminado en CRLF en playlist");
}

void TestJourneyStopsAtEachKeepRunningCheckpoint() {
    using DelaySetter = std::function<void(FakeTecflix&)>;
    const std::vector<std::tuple<DelaySetter, std::string, std::string>> cases = {
        {[](FakeTecflix& services) { services.users_me_delay_ms = 1100; },
         "GET /api/users/me", "GET /api/users/:id/quota"},
        {[](FakeTecflix& services) { services.quota_delay_ms = 1100; },
         "GET /api/users/:id/quota", "GET /api/metadata/videos"},
        {[](FakeTecflix& services) { services.metadata_list_delay_ms = 1100; },
         "GET /api/metadata/videos", "GET /api/metadata/videos/:id"},
        {[](FakeTecflix& services) { services.metadata_detail_delay_ms = 1100; },
         "GET /api/metadata/videos/:id", "GET /api/videos/:id"},
        {[](FakeTecflix& services) {
             services.streaming_status_delay_ms = 1100;
         }, "GET /api/videos/:id", "GET /api/videos/:id/index.m3u8"},
        {[](FakeTecflix& services) { services.manifest_delay_ms = 1100; },
         "GET /api/videos/:id/index.m3u8",
         "GET /api/videos/:id/segments/:segment"},
    };

    for (const auto& test_case : cases) {
        FakeTecflix services;
        std::get<0>(test_case)(services);
        const auto result = tecflix::loadtest::WorkloadRunner().Run(
            services.ReadOnlyConfig(), {1, std::chrono::seconds(1)});
        Check(result.routes.count(std::get<1>(test_case)) == 1,
              "registra la ruta que excedió el deadline");
        Check(result.routes.count(std::get<2>(test_case)) == 0,
              "detiene el recorrido antes de la ruta siguiente");
    }
}

void TestComparisonRunnerPairsEquivalentStages() {
    FakeTecflix services;
    auto config = services.ReadOnlyConfig();
    config.scenario = tecflix::loadtest::Scenario::login;

    tecflix::loadtest::ComparisonConfig comparison;
    comparison.single = config;
    comparison.dual = config;
    comparison.stages = {{1, std::chrono::seconds(1)}};

    const auto results = tecflix::loadtest::ComparisonRunner().Run(comparison);
    Check(results.size() == 1, "produce un par de resultados por etapa");
    Check(results.front().virtual_users == 1,
          "conserva el mismo nivel de concurrencia del par");
    Check(results.front().single.routes.count("POST /api/auth/login") == 1,
          "ejecuta la topología single");
    Check(results.front().dual.routes.count("POST /api/auth/login") == 1,
          "ejecuta la topología dual");
}

void TestCapacityComparisonStopsAtFirstPairedFailure() {
    FakeTecflix services;
    services.reject_logins = true;
    auto config = services.ReadOnlyConfig();
    config.scenario = tecflix::loadtest::Scenario::login;

    tecflix::loadtest::ComparisonConfig comparison;
    comparison.single = config;
    comparison.dual = config;
    comparison.stages = {
        {1, std::chrono::seconds(1)},
        {2, std::chrono::seconds(1)},
    };
    comparison.stop_on_degradation = true;

    const auto results = tecflix::loadtest::ComparisonRunner().Run(comparison);
    Check(results.size() == 1,
          "detiene el perfil capacity después de completar el primer par con error");
    Check(tecflix::loadtest::Summarize(results.front().single).failures > 0,
          "registra el rechazo en topología single");
    Check(tecflix::loadtest::Summarize(results.front().dual).failures > 0,
          "completa y registra el par dual del nivel que falló");
}

}  // namespace

int main() {
    TestReadOnlyJourneyExercisesFunctionalRoutes();
    TestLoginScenarioMeasuresAuthenticationRequests();
    TestLoginWithoutResponseIsRecordedAsFailure();
    TestJourneyRejectsInvalidVideoIdBeforeNetworkCalls();
    TestRunnerRejectsInvalidConfigurationBeforeNetworkCalls();
    TestReadOnlyJourneyRejectsFailedPreparationLogin();
    TestPreparationLoginRejectsInvalidTokenAndUserId();
    TestJourneyRecordsInvalidStatusesAndPlaylists();
    TestJourneyStopsAtEachKeepRunningCheckpoint();
    TestComparisonRunnerPairsEquivalentStages();
    TestCapacityComparisonStopsAtFirstPairedFailure();
    if (failures != 0) {
        std::cerr << failures << " prueba(s) fallida(s)\n";
        return 1;
    }
    std::cout << "Pruebas del runner loadtest: OK\n";
    return 0;
}
