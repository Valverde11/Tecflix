#pragma once

#include <cstdint>
#include <string>

namespace tecflix {

// Cliente HTTP con el que streaming reserva y devuelve espacio de la cuota de un usuario
// (POST /api/users/:id/quota/usage en la API de usuarios).
// Se autentica con el secreto compartido entre servicios (X-Service-Token), nunca con el
// JWT del navegador: un usuario no puede cambiar su propia cuota.
class QuotaClient {
public:
    enum class Outcome {
        applied,          // 200: primera aplicación o reintento idéntico
        conflict,         // 409: operationId reutilizado con otros datos
        quota_exceeded,   // 413: reserva superior a la cuota
        unauthorized,     // 401: SERVICE_SECRET rechazado
        rejected,         // otro 4xx: solicitud inválida o usuario desconocido
        uncertain         // timeout, fallo de red, 5xx o respuesta ilegible
    };

    // Resultado de Apply. used_bytes/quota_bytes solo valen si outcome es applied.
    struct Result {
        Outcome outcome;
        std::uint64_t used_bytes = 0;
        std::uint64_t quota_bytes = 0;
        int http_status = 0;
    };

    QuotaClient(std::string host, int port, std::string service_secret);

    // delta_bytes positivo reserva espacio; negativo lo devuelve.
    // El llamador debe reutilizar operation_id y delta_bytes en todo reintento.
    // Un resultado uncertain NO autoriza a usar otro ID para esa operación.
    Result Apply(std::uint64_t user_id, const std::string& operation_id,
                 std::int64_t delta_bytes) const;

private:
    std::string host_;
    int port_;
    std::string service_secret_;
};

} // namespace tecflix
