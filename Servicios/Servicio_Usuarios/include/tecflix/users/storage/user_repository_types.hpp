
#pragma once

#include <optional>

#include "tecflix/users/storage/user_record.hpp"

namespace tecflix::users {

// Resultado de una escritura en el repositorio de usuarios.
enum class WriteStatus {
  kSuccess,
  kNotFound,
  kUsernameTaken,
  kEmailTaken
};

// Resultado de Create: el estado y, si salió bien, el usuario con su id asignado.
struct CreateResult {
  WriteStatus status;
  std::optional<UserRecord> user;
};

}  // namespace tecflix::users
