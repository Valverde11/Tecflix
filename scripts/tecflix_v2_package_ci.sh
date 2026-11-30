#!/usr/bin/env bash
# Paquete de ejecutables nativos de Tecflix V2: no reconfigura ni compila nada.
set -euo pipefail
cd "$(dirname "$0")/.."
names=(user-service metadata-service tecflix-api)
if [[ $# -eq 0 ]]; then
  binaries=(build/v2/users/user-service build/v2/metadata/metadata-service build/v2/streaming/tecflix-api)
elif [[ $# -eq 3 ]]; then
  binaries=("$1" "$2" "$3")
elif [[ $# -eq 4 ]]; then
  binaries=("$1" "$2" "$3" "$4")
  names+=(tecflix-loadtest)
else
  echo 'Uso: bash scripts/tecflix_v2_package_ci.sh [USERS_BIN METADATA_BIN STREAMING_BIN [LOADTEST_BIN]]' >&2
  exit 2
fi
for binary in "${binaries[@]}"; do
  if [[ ! -f "$binary" || ! -x "$binary" ]]; then
    echo "ERROR: ejecutable faltante o sin permiso de ejecución: $binary" >&2
    exit 1
  fi
  # Un binario con cobertura (LLVM o gcov) es más lento y escribe perfiles al ejecutarse.
  if nm "$binary" 2>/dev/null | grep -Eq '__llvm_profile_runtime|__gcov_'; then
    echo "ERROR: $binary está instrumentado para cobertura; empaquete un build de release" >&2
    exit 1
  fi
done
os_name=$(uname -s | tr '[:upper:]' '[:lower:]')
arch=$(uname -m)
archive="tecflix-v2-${os_name}-${arch}"
release_dir=${TECFLIX_RELEASE_DIR:-dist}
mkdir -p "$release_dir"
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
mkdir -p "$stage/$archive"
for index in "${!names[@]}"; do
  cp -p "${binaries[$index]}" "$stage/$archive/${names[$index]}"
done
{
  echo "Sistema operativo: $os_name"
  echo "Arquitectura: $arch"
  echo "Commit: $(git rev-parse --verify HEAD 2>/dev/null || echo sin-git)"
  echo 'Mantenga lib/ junto a los ejecutables. En macOS consulte runtime.txt.'
  echo 'Requiere dependencias dinámicas del sistema, bases de datos y variables de entorno.'
  echo 'No copie ejecutables macOS a Ubuntu ni viceversa.'
  echo 'No se incluyen .env, tokens, secretos, bases de datos ni videos.'
} > "$stage/$archive/LEEME.txt"
if [[ $os_name == darwin ]]; then
  cp Documentacion/README_BINARIOS_MACOS.md "$stage/$archive/README.md"
  python3 scripts/tecflix_v2_macos_bundle.py "$stage/$archive" "${names[@]}"
fi
for bin in "${names[@]}"; do
  if command -v otool >/dev/null 2>&1; then
    otool -L "$stage/$archive/$bin" > "$stage/$archive/$bin.dependencias.txt"
  elif command -v ldd >/dev/null 2>&1; then
    ldd "$stage/$archive/$bin" > "$stage/$archive/$bin.dependencias.txt" || true
  fi
done
(
  cd "$stage/$archive"
  if command -v shasum >/dev/null 2>&1; then
    find . -type f ! -name SHA256SUMS -exec shasum -a 256 {} + > SHA256SUMS
  else
    find . -type f ! -name SHA256SUMS -exec sha256sum {} + > SHA256SUMS
  fi
)
tar -czf "$release_dir/$archive.tar.gz" -C "$stage" "$archive"
echo "Paquete creado: ${release_dir}/$archive.tar.gz"
