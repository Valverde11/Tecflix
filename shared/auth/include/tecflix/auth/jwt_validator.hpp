#pragma once

#include <cstdint>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>

// Validación de los JWT que emite la API de usuarios. La usan metadata y streaming para
// saber quién hace cada petición sin tener que preguntarle a users.
namespace tecflix::auth {

// Datos del usuario que vienen dentro de un token válido.
struct JwtClaims {
  std::uint64_t user_id;    // claim "sub"
  std::string username;     // claim "username"
  std::int64_t expires_at;  // claim "exp", segundos Unix
};

// Verifica exclusivamente el formato HS256 emitido por user-service.
// No interpreta claims sin antes comprobar la firma.
class JwtValidator {
 public:
  // Devuelve la hora actual en segundos Unix; las pruebas la reemplazan por una fija.
  using Clock = std::function<std::int64_t()>;
  static constexpr std::size_t kMinSecretSize = 32;

  // secret: el mismo AUTH_SECRET con el que users firma (al menos 32 bytes, si no lanza
  // std::invalid_argument). clock vacío = reloj del sistema.
  explicit JwtValidator(std::string secret, Clock clock = {});
  // Los claims si el token tiene firma correcta, encabezado HS256 y no venció; si no, nada.
  // La firma se compara en tiempo constante para no filtrar información por tiempos.
  std::optional<JwtClaims> Validate(const std::string& token) const;

 private:
  std::string secret_;
  Clock clock_;
};

}  // namespace tecflix::auth
