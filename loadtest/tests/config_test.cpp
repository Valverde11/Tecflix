#include "tecflix/loadtest/config.hpp"

#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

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
                        const std::string& expected_message,
                        const char* description) {
    try {
        action();
        Check(false, description);
    } catch (const std::invalid_argument& error) {
        Check(error.what() == expected_message, description);
    }
}

void TestLocalAndPrivateTargets() {
    using tecflix::loadtest::ParseTarget;
    Check(ParseTarget("http://127.0.0.1:8081").port == 8081,
          "acepta loopback con puerto explícito");
    Check(ParseTarget("http://10.12.0.4:8082").host == "10.12.0.4",
          "acepta IP privada");
    Check(ParseTarget("http://[::1]:8083").host == "::1",
          "acepta loopback IPv6");
    Check(ParseTarget("http://localhost/").url == "http://localhost",
          "normaliza slash final");
}

void TestExactExternalAllowlist() {
    using tecflix::loadtest::ParseTarget;
    CheckThrows([] { ParseTarget("http://api.example.com"); },
                "rechaza host externo no autorizado");
    const auto allowed = ParseTarget("http://api.example.com",
                                     {"api.example.com"});
    Check(allowed.host == "api.example.com", "permite host autorizado exacto");
    CheckThrows(
        [] { ParseTarget("http://other.example.com", {"api.example.com"}); },
        "no trata la allowlist como sufijo de dominio");
}

void TestRejectsUnsafeOrMalformedUrls() {
    using tecflix::loadtest::ParseTarget;
    CheckThrows([] { ParseTarget("https://localhost:8081"); },
                "rechaza protocolo distinto de HTTP");
    CheckThrows([] { ParseTarget("http://user:pass@localhost:8081"); },
                "rechaza credenciales embebidas");
    CheckThrows([] { ParseTarget("http://localhost:8081/path"); },
                "rechaza rutas en el origen");
    CheckThrows([] { ParseTarget("http://localhost:8081?debug=1"); },
                "rechaza query");
    CheckThrows([] { ParseTarget("http://localhost:65536"); },
                "rechaza puertos fuera de rango");
    CheckThrows([] { ParseTarget("http://::1:8081"); },
                "rechaza IPv6 sin corchetes");
    CheckThrows([] { ParseTarget("http://fdomain.example"); },
                "no interpreta prefijo de hostname como IPv6 privado");
    CheckThrows([] { ParseTarget("http://[::1"); },
                "rechaza IPv6 sin corchete de cierre");
    CheckThrows([] { ParseTarget("http://[::1]suffix"); },
                "rechaza sufijo inválido después de IPv6");
    CheckThrows([] { ParseTarget("http://localhost:"); },
                "rechaza puerto vacío");
    CheckThrows([] { ParseTarget("http://bad_host.local"); },
                "rechaza caracteres inválidos en host");
}

void TestRecognizesLocalHostSuffixesAndPrivateIpv6() {
    using tecflix::loadtest::ParseTarget;
    Check(ParseTarget("http://host.docker.internal").host ==
              "host.docker.internal",
          "acepta host reservado de Docker");
    Check(ParseTarget("http://api.local").host == "api.local",
          "acepta dominio local");
    Check(ParseTarget("http://api.test").host == "api.test",
          "acepta dominio de pruebas");
    Check(ParseTarget("http://[fc00::1]").host == "fc00::1",
          "acepta rango ULA IPv6 fc");
    Check(ParseTarget("http://[fd00::1]").host == "fd00::1",
          "acepta rango ULA IPv6 fd");
    Check(ParseTarget("http://api.localhost").host == "api.localhost",
          "acepta sufijo reservado localhost");
    Check(ParseTarget("http://[0:0:0:0:0:0:0:1]").host ==
              "0:0:0:0:0:0:0:1",
          "acepta loopback IPv6 expandido");
    Check(ParseTarget("http://[FC00::1]").host == "fc00::1",
          "normaliza mayúsculas antes de validar IPv6 ULA");
}

void TestPrivateIpv4BoundariesAndMalformedOctets() {
    using tecflix::loadtest::ParseTarget;
    const std::string unauthorized =
        "El destino no es local ni privado; para un entorno autorizado "
        "agregue el hostname exacto a LOADTEST_ALLOWED_HOSTS";

    for (const auto* host : {"10.255.255.255", "127.255.255.255",
                             "172.16.0.1", "172.31.255.255",
                             "192.168.0.1"}) {
        Check(ParseTarget(std::string("http://") + host).host == host,
              "acepta límites incluidos de IPv4 privada");
    }
    for (const auto* host : {"172.15.0.1", "172.32.0.1",
                             "192.167.1.1", "192.169.1.1",
                             "256.1.1.1", "1.2.3", "1.2.3.4.5",
                             "1..3.4", "1.2222.3.4", "1.x.3.4"}) {
        CheckThrowsMessage(
            [host] { ParseTarget(std::string("http://") + host); },
            unauthorized, "rechaza IPv4 fuera de rangos privados o malformada");
    }
}

void TestInvalidAuthorityHostAndPortMessages() {
    using tecflix::loadtest::ParseTarget;
    CheckThrowsMessage(
        [] { ParseTarget("http://:80"); },
        "El destino debe incluir un host",
        "informa el error de host vacío");
    CheckThrowsMessage(
        [] { ParseTarget("http://bad_host.local"); },
        "El host del destino no es válido",
        "informa caracteres inválidos en host");
    CheckThrowsMessage(
        [] { ParseTarget("http://[::1]suffix"); },
        "La autoridad de la URL no es válida",
        "informa sufijo inválido en autoridad IPv6");
    CheckThrowsMessage(
        [] { ParseTarget("http://localhost:65536"); },
        "El puerto debe estar entre 1 y 65535",
        "informa puerto fuera de rango");
    CheckThrowsMessage(
        [] { ParseTarget("http://localhost:abc"); },
        "El puerto debe estar entre 1 y 65535",
        "informa puerto no numérico");
}

void TestInvalidEnumTextHasExplicitErrors() {
    using namespace tecflix::loadtest;
    CheckThrowsMessage(
        [] { ToString(static_cast<Profile>(99)); },
        "Perfil no reconocido",
        "rechaza perfil que no pertenece al enum");
    CheckThrowsMessage(
        [] { ToString(static_cast<Scenario>(99)); },
        "Escenario no reconocido",
        "rechaza escenario que no pertenece al enum");
}

void TestProfilesAndBoundaries() {
    using namespace tecflix::loadtest;
    RunSettings settings;
    settings.profile = Profile::capacity;
    settings.max_virtual_users = 20;
    settings.stage_duration = std::chrono::seconds(30);
    const auto stages = BuildStages(settings);
    Check(stages.size() == 3, "capacidad elimina niveles duplicados");
    Check(stages[0].virtual_users == 1 && stages[2].virtual_users == 20,
          "capacidad comienza en uno y alcanza el máximo configurado");

    settings.max_virtual_users = 200;
    const auto read_only_capacity = BuildStages(settings);
    const std::vector<std::uint32_t> expected_read_only_levels = {
        1, 8, 32, 64, 128, 160, 200};
    Check(read_only_capacity.size() == expected_read_only_levels.size(),
          "capacity genera niveles read-only hasta 200 VUs");
    for (std::size_t index = 0;
         index < read_only_capacity.size() &&
         index < expected_read_only_levels.size();
         ++index) {
        Check(read_only_capacity[index].virtual_users ==
                  expected_read_only_levels[index],
              "capacity respeta los niveles progresivos acordados");
    }

    settings.scenario = Scenario::login;
    settings.max_virtual_users = 128;
    const auto login_capacity = BuildStages(settings);
    const std::vector<std::uint32_t> expected_login_levels = {1, 8, 32, 64, 128};
    Check(login_capacity.size() == expected_login_levels.size() &&
              login_capacity.back().virtual_users == 128,
          "capacity genera la rampa de login hasta 128 VUs");
    for (std::size_t index = 0;
         index < login_capacity.size() && index < expected_login_levels.size();
         ++index) {
        Check(login_capacity[index].virtual_users == expected_login_levels[index],
              "capacity respeta los niveles progresivos de login");
    }

    settings.profile = Profile::fixed;
    settings.scenario = Scenario::read_only_journey;
    settings.max_virtual_users = 201;
    CheckThrows([&] { BuildStages(settings); }, "limita concurrencia a 200 VUs");

    settings.scenario = Scenario::login;
    settings.max_virtual_users = 129;
    CheckThrows([&] { BuildStages(settings); }, "limita login a 128 VUs");

    settings.max_virtual_users = 10;
    settings.stage_duration = std::chrono::seconds(301);
    CheckThrows([&] { BuildStages(settings); }, "limita duración a 300 segundos");

        settings.stage_duration = std::chrono::seconds(0);
        CheckThrows([&] { BuildStages(settings); }, "rechaza duración cero");

        settings.stage_duration = std::chrono::seconds(10);
        settings.max_virtual_users = 0;
        CheckThrows([&] { BuildStages(settings); }, "rechaza cero VUs");

        settings.max_virtual_users = 5;
        settings.profile = Profile::smoke;
        const auto smoke_stages = BuildStages(settings);
        Check(smoke_stages.size() == 1 && smoke_stages.front().virtual_users == 1,
            "smoke produce una etapa de un usuario");

        settings.profile = Profile::fixed;
        const auto fixed_stages = BuildStages(settings);
        Check(fixed_stages.size() == 1 && fixed_stages.front().virtual_users == 5,
            "fixed produce una etapa con el máximo configurado");

        Check(ToString(Profile::smoke) == "smoke" &&
              ToString(Profile::fixed) == "fixed" &&
              ToString(Profile::capacity) == "capacity",
            "convierte todos los perfiles a texto");
        Check(ToString(Scenario::read_only_journey) == "read-only" &&
              ToString(Scenario::login) == "login",
            "convierte todos los escenarios a texto");
}

}  // namespace

int main() {
    TestLocalAndPrivateTargets();
    TestExactExternalAllowlist();
    TestRejectsUnsafeOrMalformedUrls();
    TestRecognizesLocalHostSuffixesAndPrivateIpv6();
    TestPrivateIpv4BoundariesAndMalformedOctets();
    TestInvalidAuthorityHostAndPortMessages();
    TestInvalidEnumTextHasExplicitErrors();
    TestProfilesAndBoundaries();
    if (failures != 0) {
        std::cerr << failures << " prueba(s) fallida(s)\n";
        return 1;
    }
    std::cout << "Pruebas de configuración loadtest: OK\n";
    return 0;
}
