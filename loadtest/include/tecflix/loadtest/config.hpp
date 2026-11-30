#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Configuración de una corrida de tecflix-loadtest: perfiles, escenarios y destinos.
namespace tecflix::loadtest {

// Cómo se reparte la carga en etapas (ver BuildStages).
enum class Profile {
    smoke,     // una etapa con 1 usuario: comprobar que todo responde
    fixed,     // una etapa con max_virtual_users
    capacity,  // escalera 1, 8, 32, 64, 128, 160, 200 hasta max_virtual_users
};

// Qué hace cada usuario virtual en bucle.
enum class Scenario {
    read_only_journey,  // perfil, cuota, catálogo, metadata del video, estado, playlist y un segmento
    login,              // solo POST /api/auth/login (mide el costo de PBKDF2)
};

// Un servicio a probar, ya validado: solo http://host[:puerto], sin ruta.
struct Target {
    std::string url;   // normalizada, p. ej. "http://127.0.0.1:8081"
    std::string host;
    int port = 80;
};

// Lo que pide el usuario por línea de comandos o variables de entorno.
struct RunSettings {
    Profile profile = Profile::smoke;
    Scenario scenario = Scenario::read_only_journey;
    std::uint32_t max_virtual_users = 20;
    std::chrono::seconds stage_duration{10};
};

// Un tramo de la prueba: cuántos usuarios concurrentes y durante cuánto tiempo.
struct Stage {
    std::uint32_t virtual_users = 1;
    std::chrono::seconds duration{10};
};

// Valida y normaliza una URL de destino. Por seguridad solo acepta hosts locales o de red
// privada, más los nombres exactos de allowed_hosts (LOADTEST_ALLOWED_HOSTS): así la
// herramienta no se puede apuntar por error a un servidor ajeno. Lanza std::invalid_argument.
Target ParseTarget(std::string_view url,
                   const std::vector<std::string>& allowed_hosts = {});
// Etapas según el perfil. Lanza si la concurrencia o la duración están fuera de rango.
std::vector<Stage> BuildStages(const RunSettings& settings);
// Tope de usuarios por escenario (login es más bajo porque cada login cuesta ~0.2 s de CPU).
std::uint32_t MaxVirtualUsers(Scenario scenario) noexcept;
std::string ToString(Profile profile);
std::string ToString(Scenario scenario);

}  // namespace tecflix::loadtest
