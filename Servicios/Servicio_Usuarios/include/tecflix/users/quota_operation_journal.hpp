#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>

namespace tecflix::users {

// Una operación de cuota anotada en el diario (quota_operations.log).
struct QuotaOperation {
  std::string operation_id;
  std::uint64_t user_id = 0;
  std::int64_t delta_bytes = 0;
  std::uint64_t before_bytes = 0;
  std::uint64_t after_bytes = 0;
  bool committed = false;
};

// Diario PREPARE/COMMIT que hace idempotentes las operaciones de cuota en modo archivo.
// UserService anota PREPARE antes de cambiar users.dat y COMMIT después; si el proceso
// cae en medio, al arrancar se ve qué operaciones quedaron a medias y se completan.
// Este diario no cambia el consumo del usuario por sí mismo. No usar dos procesos
// contra el mismo directorio.
class QuotaOperationJournal {
 public:
  explicit QuotaOperationJournal(std::filesystem::path path);

  // Devuelve la operación existente si ya se registró, sea pendiente o final.
  std::optional<QuotaOperation> Find(const std::string& operation_id) const;

  // Devuelve false ante el mismo ID y los mismos datos; lanza si el ID
  // pertenece a otra operación. El PREPARE debe persistir antes de users.dat.
  bool Prepare(const QuotaOperation& operation);

  // Persiste COMMIT. Debe llamarse solo después de actualizar users.dat.
  void Commit(const std::string& operation_id);

  // Permite recuperar operaciones pendientes durante el arranque.
  const std::map<std::string, QuotaOperation>& Operations() const;

 private:
  void Append(const std::string& line);
  void Replay();

  std::filesystem::path path_;
  std::map<std::string, QuotaOperation> operations_;
};

}  // namespace tecflix::users
