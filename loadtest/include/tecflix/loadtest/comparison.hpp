#pragma once

#include "tecflix/loadtest/runner.hpp"

#include <chrono>
#include <string>
#include <vector>

// Comparación de un servidor contra dos (lo que pide el PDF): la misma etapa se corre
// contra cada topología y se busca el nivel donde el sistema se degrada.
namespace tecflix::loadtest {

// Un umbral superado: en qué topología, qué métrica, cuánto se midió y cuál era el límite.
struct DegradationCriterion {
    std::string topology;
    std::string metric;
    double observed_value = 0.0;
    double threshold = 0.0;
};

// Una etapa corrida contra las dos topologías.
struct PairedStageResult {
    std::uint32_t virtual_users = 1;
    StageResult single;
    StageResult dual;
    double max_failure_percent = 1.0;
    double max_p95_ms = 2000.0;
    std::vector<DegradationCriterion> degradation_criteria;
};

struct ComparisonConfig {
    // single y dual deben ser el mismo sistema con 1 y 2 servidores por API.
    WorkloadConfig single;
    WorkloadConfig dual;
    std::vector<Stage> stages;
    std::chrono::seconds cooldown{0};
    bool stop_on_degradation = false;  // capacity: parar en el primer nivel degradado
    double max_failure_percent = 1.0;   // degradado si los fallos superan este %
    double max_p95_ms = 2000.0;         // ... o si el p95 supera estos milisegundos
};

// Umbrales superados en cualquiera de las dos topologías (vacío = sin degradación).
std::vector<DegradationCriterion> EvaluateDegradation(
    const PairedStageResult& pair, double max_failure_percent,
    double max_p95_ms);

// Corre la comparación completa (todas las etapas, single y dual).
class ComparisonRunner {
public:
    // Para cada etapa corre single y dual, alternando cuál va primero para no favorecer a
    // ninguna (caché, calentamiento), con `cooldown` de pausa entre corridas.
    std::vector<PairedStageResult> Run(const ComparisonConfig& config) const;
};

}  // namespace tecflix::loadtest
