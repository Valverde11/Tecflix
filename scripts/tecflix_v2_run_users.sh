#!/usr/bin/env bash
# Ejecutar en primer plano desde el supervisor del nodo con su entorno privado.
set -euo pipefail
binary=${1:?Ruta al ejecutable user-service del nodo}
: "${AUTH_SECRET:?Falta AUTH_SECRET}" "${SERVICE_SECRET:?Falta SERVICE_SECRET}"
: "${PGHOST:?Falta el destino de PostgreSQL}" "${PGDATABASE:?Falta la base de datos}" "${PGUSER:?Falta el rol de PostgreSQL}"
export PGCONNECT_TIMEOUT=${PGCONNECT_TIMEOUT:-3} PGTARGETSESSIONATTRS=read-write
export TECFLIX_USER_STORAGE=postgres PORT=${PORT:-8081}
exec "$binary"
