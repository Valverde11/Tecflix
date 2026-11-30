#!/usr/bin/env bash
# Build, relocate and smoke-test exactly the binaries and libraries in the archive.
set -euo pipefail
arch=$(uname -m)
case "$(uname -s) $arch" in
  "Linux aarch64") elf_pattern='ELF 64-bit.*ARM aarch64' ;;
  "Linux x86_64") elf_pattern='ELF 64-bit.*x86-64' ;;
  *) echo "Plataforma no soportada: $(uname -sm)" >&2; exit 1 ;;
esac
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"
prefix=${1:?Directorio de drivers}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
name=tecflix-v2-linux-$arch
pkg="$work/$name"
release_dir=${TECFLIX_RELEASE_DIR:-$root/dist}
mkdir -p "$pkg/lib" "$release_dir"
common=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$prefix"
        -DTECFLIX_REAL_TELEMETRY=OFF -DCMAKE_EXPORT_COMPILE_COMMANDS=ON)
build_api() {
  local src=$1 target=$2
  shift 2
  cmake -S "$src" -B "$work/build-$target" "${common[@]}" "$@"
  cmake --build "$work/build-$target" --parallel 3 --target "$target"
  if grep -Eq -- '-fprofile-instr-generate|-fcoverage-mapping|--coverage' "$work/build-$target/compile_commands.json"; then
    echo "Build de release instrumentado: $target" >&2
    exit 1
  fi
  cp "$work/build-$target/$target" "$pkg/"
  patchelf --set-rpath '$ORIGIN/lib' "$pkg/$target"
}
build_api Servicios/Servicio_Usuarios user-service -DUSER_SERVICE_ENABLE_POSTGRES=ON -DUSER_SERVICE_BUILD_TESTS=OFF
common+=("-DFETCHCONTENT_SOURCE_DIR_MBEDTLS=$work/build-user-service/_deps/mbedtls-src"
         "-DFETCHCONTENT_SOURCE_DIR_NLOHMANN_JSON=$work/build-user-service/_deps/nlohmann_json-src")
build_api tecflix-metadata/services/metadata-service metadata-service "-DFETCHCONTENT_SOURCE_DIR_HTTPLIB=$work/build-user-service/_deps/httplib-src" -DMETADATA_ENABLE_MONGO=ON -DMETADATA_BUILD_TESTS=OFF
build_api . tecflix-api -DBUILD_TESTING=OFF
# El cliente de carga solo depende de la libc/libstdc++ del sistema.
build_api loadtest tecflix-loadtest -DBUILD_TESTING=OFF
for pattern in pqxx mongocxx bsoncxx; do
  candidate="$prefix/lib/lib$pattern.so"
  soname=$(patchelf --print-soname "$candidate")
  cp -L "$candidate" "$pkg/lib/$soname"
  patchelf --set-rpath '$ORIGIN' "$pkg/lib/$soname"
done
bundle_runtime_library() {
  local soname=$1 source
  source=$(ldconfig -p | awk -v soname="$soname" '$1 == soname {print $NF; exit}')
  if [[ -z "$source" || ! -f "$source" ]]; then
    echo "No se encontró la biblioteca runtime requerida: $soname" >&2
    exit 1
  fi
  cp -L "$source" "$pkg/lib/$soname"
  patchelf --set-rpath '$ORIGIN' "$pkg/lib/$soname"
}
bundle_runtime_library libmongoc-1.0.so.0
bundle_runtime_library libbson-1.0.so.0
bundle_runtime_library libutf8proc.so.3
cp -R "$prefix/licenses" "$pkg/"
cp Documentacion/README_BINARIOS_LINUX.md "$pkg/README.md"
(
  cd "$pkg"
  { uname -sm; cat /etc/os-release; "${CXX:-c++}" --version; cmake --version; dpkg-query -W libpq5 libmongoc-1.0-0* libbson-1.0-0* ffmpeg; } > toolchain.txt
  echo "libpqxx 7.10.2 / mongo-cxx-driver 3.10.2" >> toolchain.txt
  git -C "$root" rev-parse HEAD >> toolchain.txt
  for binary in user-service metadata-service tecflix-api tecflix-loadtest; do
    file "$binary" | tee "$binary.file" | grep -E "$elf_pattern"
    ldd "./$binary" > "$binary.ldd"
    if grep -q 'not found' "$binary.ldd"; then cat "$binary.ldd"; exit 1; fi
  done
  find . -type f ! -name SHA256SUMS -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS
)
tar -czf "${release_dir}/$name.tar.gz" -C "$work" "$name"
mkdir "$work/extracted"
tar -xzf "${release_dir}/$name.tar.gz" -C "$work/extracted"
(cd "$work/extracted/$name" && sha256sum -c SHA256SUMS)
"$work/extracted/$name/tecflix-loadtest" --help > /dev/null
python3 scripts/tecflix_v2_repository_fixture.py postgres python3 scripts/tecflix_v2_binary_smoke.py "$work/extracted/$name"
