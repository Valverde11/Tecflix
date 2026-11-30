#pragma once

#include "tecflix/loadtest/config.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

// Línea de comandos de tecflix-loadtest (ver CommandLineUsage o --help).
namespace tecflix::loadtest {

// Opciones ya interpretadas. Los *_set indican si el valor vino explícito, porque cada
// perfil tiene sus propios valores por defecto.
struct CommandLineArguments {
    std::string single_users_url;
    std::string single_metadata_url;
    std::string single_streaming_url;
    std::string dual_users_url;
    std::string dual_metadata_url;
    std::string dual_streaming_url;
    std::filesystem::path output_parent;
    Profile profile = Profile::smoke;
    Scenario scenario = Scenario::read_only_journey;
    std::uint32_t max_virtual_users = 20;
    std::chrono::seconds stage_duration{10};
    std::chrono::seconds cooldown{0};
    double max_failure_percent = 1.0;
    double max_p95_ms = 2000.0;
    std::string username;
    std::string password;
    std::string video_id;
    std::vector<std::string> allowed_hosts;
    bool show_help = false;
    bool stage_duration_set = false;
    bool max_virtual_users_set = false;
    bool cooldown_set = false;
};

const char* CommandLineUsage() noexcept;
// Lee los argumentos; lo que falta se toma de `environment` (variables LOADTEST_*), y las
// credenciales (LOADTEST_USERNAME y LOADTEST_PASSWORD) solo del entorno, para que no queden
// en el historial de la terminal.
// Lanza std::invalid_argument con un mensaje en español si algo no es válido.
CommandLineArguments ParseCommandLine(
    const std::vector<std::string>& arguments,
    const std::map<std::string, std::string>& environment);

}  // namespace tecflix::loadtest
