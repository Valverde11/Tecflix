#include "tecflix/telemetry/config.hpp"

#include <cstdlib>
#include <utility>

namespace tecflix::telemetry {
    namespace {     // vuelve EnvOr privada de este archivo, nadie más la puede usar
        // Devuelve la variable de entorno si existe y no está vacía; sino, el valor de respaldo.
        std::string EnvOr(const char* name, const std::string& fallback) {
            const char* value = std::getenv(name);  // Pregunta al sistema por una variable de entorno
            if (value == nullptr || *value == '\0') {   // Devuelve nullptr si no existe, por eso se revisa antes de usarla
                return fallback;                        // *value == '\0' detecta el caso de una variable que existe pero está vacía
            }
            return value;
        }

        std::string WithoutTrailingSlashes(std::string base) {
            while (!base.empty() && base.back() == '/') {
                base.pop_back();    // quita barras finales para no duplicarlas
            }
            return base;
        }
    }   // namespace

    Config ConfigFromEnv(const std::string& default_service_name) {
        return Config{
            EnvOr("OTEL_SERVICE_NAME", default_service_name),               // estándar de OpenTelemetry
            EnvOr("SERVICE_INSTANCE_ID", "instance-1"),                     // Guardamos la dirección base en http://localhost:4318
            EnvOr("OTEL_EXPORTER_OTLP_ENDPOINT", "http://localhost:4318"),   // estándar de OpenTelemetry
            EnvOr("TECFLIX_OTLP_SECONDARY_ENDPOINT", ""),
            ParseSampleRatio(EnvOr("TECFLIX_TRACE_SAMPLE_RATIO", "")),
        };
    }

    std::string MetricsURL(const Config& config) {
        return MetricsURL(config.otlp_endpoint);
    }

    std::string MetricsURL(std::string base) {
        return WithoutTrailingSlashes(std::move(base)) + "/v1/metrics";
    }

    std::string TracesURL(std::string base) {
        return WithoutTrailingSlashes(std::move(base)) + "/v1/traces";
    }

    double ParseSampleRatio(const std::string& text) {
        constexpr double kKeepAll = 1.0;
        if (text.empty()) {
            return kKeepAll;
        }
        char* end = nullptr;
        const double ratio = std::strtod(text.c_str(), &end);   // strtod siempre fija `end`
        const bool fully_parsed = *end == '\0';
        // !(a <= b) también descarta NaN, que no cumple ninguna comparación.
        if (!fully_parsed || !(ratio >= 0.0) || !(ratio <= 1.0)) {
            return kKeepAll;
        }
        return ratio;
    }
}   //namespace tecflix::telemetry
