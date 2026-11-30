#pragma once
#include <functional>
#include <memory>
#include <string>

#include "tecflix/telemetry/config.hpp"
#include "tecflix/telemetry/process_stats.hpp"

namespace tecflix::telemetry {

    // Lo único que el resto del equipo necesita saber: anotar una solicitud.
    class HttpMetrics {     // clase abstract, (= 0): es un contrato y puede tener varias implementaciones
        public:
            virtual ~HttpMetrics() = default;
            virtual void Record(const std::string& method, const std::string & route,
                                int status_code, double duration_seconds) = 0;
    };

    // Versión "muda": no mide nada. Sirve para pruebas unitarias sin Collector.
    class NoOpHttpMetrics final : public HttpMetrics {
        public:
        void Record(const std::string&, const std::string&, int, double) override {}
    };

    // Un span de servidor abierto: una petición HTTP en curso dentro de una traza.
    struct ServerSpan {
        // Encabezado W3C "traceparent" de ESTE span. Se reenvía en las llamadas a otros
        // servicios para que sus spans queden como hijos en la misma traza. Vacío si no se traza.
        std::string traceparent;
        // Cierra el span con el código HTTP final. Llamarlo una sola vez.
        std::function<void(int status_code)> end;
    };

    // Contrato de las trazas, con las mismas reglas que HttpMetrics: `route` es el patrón
    // ("/api/videos/:id"), nunca la URL real.
    class HttpTracer {
        public:
            virtual ~HttpTracer() = default;
            // `incoming_traceparent` es el encabezado recibido (puede venir vacío o inválido:
            // en ese caso la petición empieza una traza nueva).
            virtual ServerSpan StartServerSpan(const std::string& method, const std::string& route,
                                               const std::string& incoming_traceparent) = 0;
    };

    // Versión "muda" de las trazas, para pruebas y compilaciones sin OpenTelemetry.
    class NoOpHttpTracer final : public HttpTracer {
        public:
            ServerSpan StartServerSpan(const std::string&, const std::string&,
                                       const std::string&) override {
                return ServerSpan{"", [](int) {}};
            }
    };

    // Telemetría de un proceso: crea los exportadores OTLP de métricas y trazas hacia el
    // Collector y entrega los objetos para anotar cada petición. Además publica sola, en
    // cada exportación, la CPU (process.cpu.time) y la memoria (process.memory.usage) del
    // proceso. Crear una sola al arrancar y mantenerla viva mientras el servidor atiende;
    // al destruirse envía lo pendiente.
    class Telemetry {
        public:
            explicit Telemetry(const Config& config);
            // Igual, pero con otra fuente de CPU/memoria (las pruebas usan una falsa).
            Telemetry(const Config& config, ProcessStatsReader process_stats);
            ~Telemetry();

            Telemetry(const Telemetry&) = delete;           // una sola "central" por programa
            Telemetry& operator=(const Telemetry&) = delete;

            HttpMetrics& Http();
            HttpTracer& Traces();
            bool ForceFlush();                              // true si métricas y trazas se enviaron

        private:
            struct Impl;
            std::unique_ptr<Impl> impl_;
    };
}   // namespace tecflix::telemetry