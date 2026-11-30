#pragma once

#include "tecflix/loadtest/comparison.hpp"

#include <filesystem>
#include <string>
#include <vector>

// Resumen y reporte (JSON + CSV) de una comparación single contra dual.
namespace tecflix::loadtest {

// Totales de una etapa en una topología, sumando todas las rutas.
struct TopologySummary {
    std::uint64_t requests = 0;
    std::uint64_t failures = 0;
    std::uint64_t successful_requests = 0;
    std::uint64_t rejected_requests = 0;  // respuestas 429 o 503: el sistema rechazó la carga
    double requests_per_second = 0.0;
    double successful_requests_per_second = 0.0;
    double failure_percent = 0.0;
    double p50_milliseconds = 0.0;
    double p95_milliseconds = 0.0;
    double p99_milliseconds = 0.0;
};

TopologySummary Summarize(const StageResult& stage);
// Escribe en output_directory un JSON con todo el detalle y un CSV con una fila por etapa.
void WriteComparisonReport(const std::filesystem::path& output_directory,
                          const std::string& profile,
                          const std::string& scenario,
                          const WorkloadConfig& single,
                          const WorkloadConfig& dual,
                          const std::vector<PairedStageResult>& results);

}  // namespace tecflix::loadtest
