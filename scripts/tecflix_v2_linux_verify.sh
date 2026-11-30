#!/usr/bin/env bash
# Inspect the extracted archive using the runtime host's loader.
set -euo pipefail
unset LD_LIBRARY_PATH LD_PRELOAD
pkg=$(cd "${1:?directorio del paquete}" && pwd -P)
cd /tmp
case $(uname -m) in
  aarch64) machine=AArch64 ;;
  x86_64) machine='Advanced Micro Devices X86-64' ;;
  *) exit 1 ;;
esac
(cd "$pkg" && sha256sum --quiet -c SHA256SUMS)
for elf in "$pkg"/{user-service,metadata-service,tecflix-api,tecflix-loadtest} "$pkg"/lib/*; do
  LC_ALL=C readelf -h "$elf" | grep -F 'Machine:' | grep -F "$machine"
  dynamic=$(readelf -d "$elf")
  if [[ $elf == "$pkg"/lib/* ]]; then expected='$ORIGIN'; else expected='$ORIGIN/lib'; fi
  grep -F '(RUNPATH)' <<< "$dynamic" | grep -F "[$expected]"
  if grep -Eq 'NEEDED.*\[[^]]*/' <<< "$dynamic"; then
    echo "DT_NEEDED con ruta: $elf" >&2
    exit 1
  fi
  resolved=$(ldd "$elf")
  if grep -q 'not found' <<< "$resolved"; then echo "$resolved" >&2; exit 1; fi
  while read -r name arrow location rest; do
    if [[ $arrow == '=>' && -f "$pkg/lib/$name" ]]; then
      test "$(realpath "$location")" = "$pkg/lib/$name"
    fi
  done <<< "$resolved"
done
ldd "$pkg/metadata-service" | grep -F 'libmongocrypt.so.0 =>' | grep -F "$pkg/"
"$pkg/tecflix-loadtest" --help >/dev/null
