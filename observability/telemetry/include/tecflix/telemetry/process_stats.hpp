#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

// Uso de recursos del propio proceso (CPU y memoria), para el panel "desempeño de cada
// componente" del dashboard. Lo exporta Telemetry como métricas OpenTelemetry.
namespace tecflix::telemetry {

// Un valor negativo significa "no disponible" (el sistema no lo dio): esa métrica no se
// publica en esa lectura.
struct ProcessStats {
    double cpu_seconds = -1.0;         // CPU usada desde que arrancó (usuario + sistema)
    std::int64_t resident_bytes = -1;  // memoria física ocupada ahora (RSS)
};

// Lee las estadísticas del proceso actual en Linux y macOS. En Windows no está
// implementado y devuelve ambos valores como no disponibles.
ProcessStats ReadProcessStats();

// Función que entrega las estadísticas. Telemetry usa ReadProcessStats; las pruebas
// pasan una falsa para controlar los valores y simular fallos.
using ProcessStatsReader = std::function<ProcessStats()>;

// Bytes residentes según el contenido de /proc/self/statm de Linux ("total residentes ...",
// en páginas). Nada si el texto no tiene ese formato o page_size no es positivo.
// Es una función pura para poder probarla en cualquier sistema.
std::optional<std::int64_t> ResidentBytesFromStatm(const std::string& statm, long page_size);

}  // namespace tecflix::telemetry
