#pragma once

#include "tecflix/loadtest/config.hpp"
#include "tecflix/loadtest/metrics.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

// Ejecución de una etapa: N usuarios virtuales en paralelo durante un tiempo fijo.
namespace tecflix::loadtest {

// Contra qué sistema se corre y con qué cuenta de prueba.
struct WorkloadConfig {
    Target users;
    std::optional<Target> metadata;   // obligatorio en read_only_journey
    std::optional<Target> streaming;  // obligatorio en read_only_journey
    std::string username;
    std::string password;
    std::string video_id;             // video listo que se reproduce en el recorrido
    Scenario scenario = Scenario::read_only_journey;
};

// Lo medido en una etapa.
struct StageResult {
    std::uint32_t virtual_users = 1;
    std::chrono::seconds configured_duration{0};
    double elapsed_seconds = 0.0;
    std::uint64_t completed_iterations = 0;
    std::map<std::string, RouteMetrics> routes;
};

// Genera la carga de una etapa contra una topología.
class WorkloadRunner {
public:
    // Un hilo por usuario virtual, cada uno con sus propias conexiones keep-alive. Todos
    // arrancan a la vez y se detienen al vencer stage.duration. Lanza si la configuración
    // es inválida o si falla el login inicial de read_only_journey.
    StageResult Run(const WorkloadConfig& config, const Stage& stage) const;
};

}  // namespace tecflix::loadtest
