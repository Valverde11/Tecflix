#!/usr/bin/env bash
# Invocar en un runner Linux (aarch64 o x86_64) después de instalar libpq-dev y libmongoc-dev.
set -euo pipefail
prefix=${1:?Directorio privado de instalación}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
build_driver() {
  local project=$1 url=$2 tag=$3 sha=$4
  shift 4
  git clone --quiet --depth 1 --branch "$tag" "$url" "$work/$project"
  test "$(git -C "$work/$project" rev-parse HEAD)" = "$sha"
  cmake -S "$work/$project" -B "$work/$project-build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" \
    -DCMAKE_INSTALL_LIBDIR=lib -DBUILD_TESTING=OFF "$@"
  cmake --build "$work/$project-build" --parallel 3
  cmake --install "$work/$project-build"
  mkdir -p "$prefix/licenses/$project"
  local license
  for license in "$work/$project"/COPYING* "$work/$project"/LICENSE* "$work/$project"/NOTICE*; do
    if [[ -f "$license" ]]; then cp "$license" "$prefix/licenses/$project/"; fi
  done
  test -n "$(ls -A "$prefix/licenses/$project")"
}
build_driver pqxx https://github.com/jtv/libpqxx.git 7.10.2 8e6fab35069eee92ce6729f8a4f775df31342b75 \
  -DBUILD_SHARED_LIBS=ON -DSKIP_BUILD_TEST=ON
build_driver mongocxx https://github.com/mongodb/mongo-cxx-driver.git r3.10.2 3166bdb49b717ce1bc30f46cc2b274ab1de7005b \
  -DBUILD_VERSION=3.10.2 -DCMAKE_CXX_STANDARD=17 -DBUILD_SHARED_LIBS=ON \
  -DENABLE_TESTS=OFF -DENABLE_EXAMPLES=OFF -DENABLE_UNINSTALL=OFF
