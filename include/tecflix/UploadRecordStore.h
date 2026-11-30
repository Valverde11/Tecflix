#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace tecflix {

// Lo que streaming recuerda de cada video, guardado en <video>/upload_state.json.
// Permite retomar el trabajo tras un reinicio sin cobrar ni devolver la cuota dos veces.
struct UploadRecord {
    std::string video_id;           // 32 caracteres hexadecimales
    std::uint64_t owner_id = 0;     // id del usuario que lo subió
    std::uint64_t size_bytes = 0;   // bytes cobrados a la cuota
    // queued, processing, ready, failed o deleting (borrado pedido, aún no terminado).
    std::string status;
    // Siempre "video-<id>-reserve": el mismo id en cada reintento hace la reserva idempotente.
    std::string quota_operation_id;
    // Estado de la cuota:
    //   not_requested   streaming corre sin control de cuota
    //   pending         reserva enviada, resultado aún desconocido (se reintenta)
    //   applied         reserva confirmada por users
    //   denied          users rechazó la reserva (p. ej. cuota llena)
    //   release_pending hay que devolver los bytes (se reintenta hasta confirmarlo)
    //   released        bytes devueltos
    std::string quota_state = "not_requested";
};

// Guarda y lee los UploadRecord. Cada Save escribe un archivo temporal, lo sincroniza a
// disco y lo renombra sobre el anterior: tras una caída queda la versión vieja o la nueva
// completa, nunca un archivo a medias.
class UploadRecordStore {
public:
    // root: la misma carpeta de videos de VideoService (se crea si no existe).
    explicit UploadRecordStore(std::filesystem::path root);
    // Lanza std::runtime_error si el registro es inválido o no se pudo escribir.
    void Save(const UploadRecord& record) const;
    // Lee todos los registros. Ignora carpetas sin upload_state.json (subidas que no
    // llegaron a registrarse) y lanza si alguno está corrupto.
    std::vector<UploadRecord> LoadAll() const;
private:
    std::filesystem::path root_;
};

}  // namespace tecflix
