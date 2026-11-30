#pragma once

#include <filesystem>
#include <string>

namespace tecflix {

// Convierte un video subido a HLS (lo que reproduce Shaka) llamando al programa FFmpeg.
//
// Resultado en output_directory: index.m3u8 y segment_00000.ts, segment_00001.ts, ...
// de unos 6 s cada uno (H.264 + AAC). La playlist apunta a "segments/<nombre>", que es
// la ruta con la que streaming sirve cada segmento.
class FfmpegTranscoder {
public:
    // executable: nombre o ruta de FFmpeg (se busca en el PATH si no es una ruta).
    explicit FfmpegTranscoder(std::string executable);

    // Bloquea hasta que FFmpeg termina. Devuelve su código de salida (0 = éxito) o -1 si
    // no se pudo lanzar el proceso.
    int transcode(const std::filesystem::path& input,
                  const std::filesystem::path& output_directory) const;

private:
    std::string executable_;
};

}  // namespace tecflix
