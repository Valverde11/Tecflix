#pragma once
#include <cstdint>
#include <string>

namespace tecflix::users {
// Cuota de un usuario después de aplicar una operación.
struct QuotaState {
  std::uint64_t quota_bytes = 0;  // espacio total (fijo, no se puede cambiar)
  std::uint64_t used_bytes = 0;   // espacio ocupado por sus videos
};

// Aplica cambios de cuota de forma atómica e idempotente: repetir el mismo operation_id
// con los mismos datos no vuelve a cobrar. Lo implementa PostgresUserRepository con una
// transacción; en modo archivo, UserService usa en su lugar QuotaOperationJournal.
class IQuotaStore {
 public:
  virtual ~IQuotaStore() = default;
  // delta_bytes > 0 reserva y < 0 devuelve. Lanza UserError si no hay espacio, si se
  // devuelve más de lo usado o si el operation_id ya se usó con otros datos.
  virtual QuotaState Apply(std::uint64_t id, const std::string& operation_id,
                           std::int64_t delta_bytes) = 0;
};
}  // namespace tecflix::users
