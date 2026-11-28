#!/usr/bin/env bash
# Ejecutar después de configurar los tres builds con cobertura de Clang.
set -euo pipefail
exec python3 "$(dirname "$0")/tecflix_v2_cpp_coverage.py" "$@"
