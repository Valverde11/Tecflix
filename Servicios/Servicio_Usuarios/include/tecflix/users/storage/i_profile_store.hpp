#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "tecflix/users/storage/user_repository_types.hpp"

namespace tecflix::users {

// Cambios campo por campo: lo que viene vacío conserva el valor actual.
struct ProfilePatch {
  std::optional<std::string> username;
  std::optional<std::string> email;
  std::optional<std::array<std::uint8_t, UserRecord::kPasswordHashSize>> password_hash;
  std::optional<std::array<std::uint8_t, UserRecord::kSaltSize>> salt;
};

// Resultado de aplicar un ProfilePatch: el estado y, si salió bien, el usuario ya actualizado.
struct ProfilePatchResult {
  WriteStatus status = WriteStatus::kNotFound;
  std::optional<UserRecord> user;
};

// Actualiza solo los campos pedidos en una sola operación atómica (PostgreSQL). En modo
// archivo UserService lee el registro, lo modifica y llama a IUserRepository::Update.
class IProfileStore {
 public:
  virtual ~IProfileStore() = default;
  virtual ProfilePatchResult ApplyProfilePatch(std::uint64_t id,
                                                const ProfilePatch& patch) = 0;
};

}  // namespace tecflix::users
