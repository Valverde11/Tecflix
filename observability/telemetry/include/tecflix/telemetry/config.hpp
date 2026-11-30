#pragma once    // Evita que el compilador lea este archivo dos veces
#include <string>


namespace tecflix::telemetry    // Apellido que evita choques de nombrees con el código de los integrantes del grupo
{
// Paquete de datos con nombre, como una ficha con tres campos.
struct Config {
    std::string service_name;   // quíen soy: "user-service", "metadata-service"...
    std::string instance_id;    // cuál copia soy: "maquina-A", "maquina-B"
    std::string otlp_endpoint;  // dónde está el Collector, sin la ruta final
    std::string secondary_otlp_endpoint{};
    // Fracción de trazas nuevas que se guardan (0 a 1). Una petición que ya trae un
    // traceparent sigue la decisión de quien la originó, para no cortar trazas a la mitad.
    double trace_sample_ratio = 1.0;
};

// Lee la configuración del entorno; si falta algo, usa valores por defecto
Config ConfigFromEnv(const std::string& default_service_name);

// Construye la URL completa a la que se envían las métricas
std::string MetricsURL(const Config& config);   // "Dame la ficha sin copiarla (&) y te prometo no modificarla (const)"
std::string MetricsURL(std::string base);

// Igual que MetricsURL, pero para los spans ("/v1/traces").
std::string TracesURL(std::string base);

// Interpreta TECFLIX_TRACE_SAMPLE_RATIO: número entre 0 y 1. Si falta o no es válido, 1.
double ParseSampleRatio(const std::string& text);
}   // namespace tecflix::telemetry
