#!/usr/bin/env bash
# Copy the exact distro SONAMEs and the Debian redistribution notices.
set -euo pipefail
pkg=${1:?directorio del paquete}
bundle_runtime_library() {
  local soname=$1 source owner
  source=$(ldconfig -p | awk -v soname="$soname" '$1 == soname && !found {print $NF; found=1}')
  if [[ -z "$source" || ! -f "$source" ]]; then
    echo "No se encontró la biblioteca runtime requerida: $soname" >&2
    exit 1
  fi
  test "$(patchelf --print-soname "$source")" = "$soname"
  owner=$(dpkg-query -S "$(realpath "$source")" | head -1 | cut -d: -f1)
  mkdir -p "$pkg/licenses/$owner"
  cp -L "/usr/share/doc/$owner/copyright" "$pkg/licenses/$owner/"
  cp -L "$source" "$pkg/lib/$soname"
  patchelf --set-rpath '$ORIGIN' "$pkg/lib/$soname"
}
bundle_runtime_library libmongoc-1.0.so.0
bundle_runtime_library libbson-1.0.so.0
bundle_runtime_library libmongocrypt.so.0
bundle_runtime_library libutf8proc.so.3
