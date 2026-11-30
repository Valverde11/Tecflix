
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "tecflix/users/storage/user_repository_types.hpp"

namespace tecflix::users {

// Dónde se guardan los usuarios. Hay dos implementaciones y se elige con
// TECFLIX_USER_STORAGE (ver src/main.cpp):
//   - UserRepository ("file", por defecto): archivo binario users.dat con índices en
//     árbol B en disco por id, nombre de usuario y correo (lo que pide el PDF).
//   - PostgresUserRepository ("postgres"): para la V2 con dos nodos y failover.
// UserService solo conoce esta interfaz, así que no cambia según el almacenamiento.
class IUserRepository {
 public:
  virtual ~IUserRepository() = default;

  // Guarda un usuario nuevo y le asigna id. kUsernameTaken/kEmailTaken si ya existen.
  virtual CreateResult Create(const UserRecord& draft) = 0;

  virtual std::optional<UserRecord> FindById(
      std::uint64_t id) = 0;

  virtual std::optional<UserRecord> FindByUsername(
      const std::string& username) = 0;

  // Reemplaza el registro con el mismo id (y actualiza los índices si cambió el nombre
  // o el correo).
  virtual WriteStatus Update(const UserRecord& record) = 0;

  // false si el usuario no existía.
  virtual bool Remove(std::uint64_t id) = 0;
};

}  // namespace tecflix::users
