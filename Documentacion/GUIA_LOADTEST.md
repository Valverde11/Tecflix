# GUIA_LOADTEST.md — Guía de pruebas de carga

Esta guía describe la implementación C++ de pruebas de carga en `loadtest/`, su uso y la interpretación de resultados. La especificación de requisitos y decisiones está en `SPEC_LOADTEST.md`.

## 1. Estado actual

**Implementado:** CLI C++17 `tecflix-loadtest`, escenarios `login` y `read-only`, perfiles `smoke`, `fixed` y `capacity`, comparación pareada y reportes JSON/CSV con p50/p95/p99 y throughput de respuestas válidas. Hay seis CTest. La última cobertura completa anterior a estos cambios dio 97.00% líneas, 100.00% funciones, 96.50% regiones y 89.49% branches; el gate de branches falla. Los tests focales actuales de Config y Report pasan 2/2; suite completa/cobertura pendientes de repetir.

**Requerido, pendiente:** escenarios independientes `catalog`, `playback` y `upload`; rampa 1/8/32/64/128; p99, throughput de respuestas válidas y datos CPU/RAM por ventana. No se ejecutaron campañas single/dual en este ciclo.

**Topología:** Compose dual declara dos procesos por API y `docker compose config -q` pasó. No se levantó. Sigue **“provisional, solo valida la herramienta”** porque comparte un host, Mongo standalone y volúmenes locales sin coordinación de escrituras.

**Pendiente:** Users V2 requiere PostgreSQL/Patroni compartido; Streaming necesita almacenamiento común, exclusión y fencing. La campaña de upload exige datos y cuota desechables. CPU/RAM se deben recoger con un agente externo identificado. No se han registrado resultados nuevos de despliegues V1/V2.

El PDF V2 pide encontrar límites mediante carga/estrés concurrente y comparar uno contra dos servidores: observar cuándo se afecta el rendimiento y cuándo se rechazan solicitudes. El harness es C++ nativo (no k6); el dashboard puede aportar evidencia complementaria, pero no es requisito para compilar o ejecutar el generador.

## 2. Qué componentes se medirán y por qué

| Componente | Responsabilidad actual | Motivo para incluirlo en pruebas |
|---|---|---|
| API de Usuarios | URLs single/dual para login y lectura | En upload, la cuota debe ser idempotente y su reserva se verifica antes/después. |
| API de Metadata | URLs `single` y `dual`, requeridas para `read-only` | Consulta catálogo paginado y detalle del video de prueba. |
| API de Streaming | URLs `single` y `dual`, requeridas para `read-only` | Consulta estado, manifiesto HLS y un segmento de un video ya listo. |
| Topología dual | La proporciona el equipo por medio de las URLs `dual` (por ejemplo, balanceador hacia dos instancias) | El runner no crea balanceadores, despliegues, replicación de datos ni storage. |
| Métricas del runner | Agregadas dentro del proceso C++ | Mide solicitudes, respuestas válidas, códigos, fallos, p50/p95/p99 y 429/503. No recolecta CPU/RAM ni consulta Prometheus. |

Las topologías, cuentas de prueba y video deben estar preparados por el equipo antes de correr el programa. Las URLs deben apuntar a orígenes HTTP sin rutas ni credenciales.

## 3. Cómo se interpretará una ejecución

**Implementado hoy:** `smoke` usa 1 VU; `capacity` usa la rampa 1, 8, 32, 64, 128, 160, 200 y topes de 200 para `read-only`, 128 para `login`.

**Carga no ejecutada:** la rampa está configurada, pero no se ha medido contra servicios single/dual. Cada etapa dura 1–300 s y `--max-vus` limita el máximo.

El runner ejecuta las dos configuraciones de forma secuencial con igual carga y alterna cuál inicia primero entre etapas. En `capacity`, completa el par `single`/`dual` del nivel y se detiene si cualquiera supera estrictamente `--max-failure-percent` o `--max-p95-ms`. Defaults: 1% de fallos y 2000 ms p95. El porcentaje acepta 0–100 inclusive; p95 debe ser finito y no negativo. `comparison.json` indica si se detuvo, índice de etapa, VUs, límites y criterios por topología. `--cooldown-seconds` acepta 0–300 s; el predeterminado es 15 s para `capacity` y 0 s para otros perfiles.

Los fallos incluyen errores de red, respuestas no 2xx y contenido inválido. El throughput de éxito debe excluir toda respuesta fallida. `rejected_requests` cuenta 429/503. El reporte actual no contiene p99 ni telemetría de CPU/RAM.

## 4. Seguridad y repetibilidad

- Ejecutar únicamente contra servicios propios/locales o un entorno de prueba autorizado. Los hosts privados o locales se aceptan por defecto; un hostname externo debe figurar exactamente en `LOADTEST_ALLOWED_HOSTS`.
- **Restricción implementada en CLI; validación local pendiente:** `smoke` solo acepta hosts locales/privados y rechaza hosts externos aunque estén en `LOADTEST_ALLOWED_HOSTS`. `fixed` y `capacity` sí admiten hosts externos incluidos exactamente en esa allowlist, con autorización explícita del entorno.
- No se permite HTTPS en esta versión del parser de destino; las URL con credenciales, rutas, queries o fragmentos se rechazan.
- `read-only` no modifica registros. `upload` todavía no es un escenario del runner; cualquier futura implementación requiere cuentas, Mongo, almacenamiento y cuotas desechables, más comprobación de limpieza.
- No guardar credenciales, tokens ni reportes voluminosos en Git. Resultados crudos van a `performance/results/`, excluido por `.gitignore`.
- Usar límites del generador conservadores y ejecutar pruebas únicamente cuando el destino y el volumen de carga estén verificados.

## 5. Construcción y ejecución

El proyecto de carga soporta únicamente Linux y macOS; Windows está fuera de alcance. Requiere CMake 3.20+, compilador C++17, Threads, nlohmann-json 3.11+ y cpp-httplib ya versionado en el repositorio. En Linux, instala CMake, un compilador C++ y nlohmann-json desde el gestor de paquetes de tu distribución. En macOS, instala las dependencias con Homebrew:

```bash
brew install cmake nlohmann-json
```

En Linux, configura, compila y ejecuta CTest desde la raíz del repositorio:

```bash
cmake -S loadtest -B build/loadtest -DBUILD_TESTING=ON
cmake --build build/loadtest --parallel
ctest --test-dir build/loadtest --output-on-failure
```

En macOS, indica a CMake la ubicación de nlohmann-json de Homebrew y ejecuta los mismos pasos:

```bash
cmake -S loadtest -B build/loadtest -DBUILD_TESTING=ON \
  -DCMAKE_PREFIX_PATH="$(brew --prefix nlohmann-json)"
cmake --build build/loadtest --parallel
ctest --test-dir build/loadtest --output-on-failure
```

Para ver todas las opciones en cualquiera de las plataformas soportadas:

```bash
build/loadtest/tecflix-loadtest --help
```

El CLI actualmente anuncia esta forma de invocación:

```text
tecflix-loadtest --single-users-url URL --dual-users-url URL --output DIR
  [--single-metadata-url URL --single-streaming-url URL]
  [--dual-metadata-url URL --dual-streaming-url URL]
  [--profile smoke|fixed|capacity] [--scenario read-only|login]
  [--max-vus N] [--stage-seconds N] [--cooldown-seconds N]
  [--max-failure-percent N] [--max-p95-ms N]
```

Los umbrales se aplican al perfil `capacity`; se pueden pasar también en otros perfiles, donde no detienen el escalamiento. Las credenciales se pasan solo como variables de entorno. Ejemplo `read-only` con perfil `smoke` contra destinos locales (reemplazar direcciones y datos por servicios de prueba preparados):

```bash
export LOADTEST_USERNAME='cuenta-de-prueba'
export LOADTEST_PASSWORD='contraseña-de-prueba'
export LOADTEST_VIDEO_ID='0123456789abcdef0123456789abcdef'

build/loadtest/tecflix-loadtest \
  --single-users-url http://127.0.0.1:8081 \
  --single-metadata-url http://127.0.0.1:8082 \
  --single-streaming-url http://127.0.0.1:8083 \
  --dual-users-url http://127.0.0.1:8181 \
  --dual-metadata-url http://127.0.0.1:8182 \
  --dual-streaming-url http://127.0.0.1:8183 \
  --scenario read-only --profile smoke --max-vus 1 --stage-seconds 10 \
  --output performance/results
```

El escenario `login` solo requiere las URLs de Usuarios `single` y `dual`; no se le pasan metadata, streaming ni `LOADTEST_VIDEO_ID`:

```bash
build/loadtest/tecflix-loadtest \
  --single-users-url http://127.0.0.1:8081 \
  --dual-users-url http://127.0.0.1:8181 \
  --scenario login --profile smoke --stage-seconds 10 \
  --output performance/results
```

Ajustar deliberadamente `--profile`, `--max-vus`, `--stage-seconds`, `--cooldown-seconds`, `--max-failure-percent` y `--max-p95-ms` a la capacidad segura del entorno. Las corridas `smoke` son solo locales/privadas; el parser rechaza hosts externos incluso si están en la allowlist. Para `fixed` y `capacity`, los destinos externos requieren `LOADTEST_ALLOWED_HOSTS` con el hostname exacto y autorización previa.

Cada ejecución crea un subdirectorio `run-<UTC timestamp>` con JSON/CSV de solicitudes, errores, rechazos, throughput total y exitoso, p50/p95/p99 y cambios. El runner no mide CPU ni RAM: esas series salen de los paneles "CPU por instancia" y "Memoria por instancia" del dashboard (métricas `process.cpu.time` y `process.memory.usage` que publica cada API con telemetría real). Guarda capturas de la misma ventana de tiempo.

La suite CTest incluye `TecflixLoadtestConfig`, `TecflixLoadtestMetrics`, `TecflixLoadtestRunner`, `TecflixLoadtestComparison`, `TecflixLoadtestReport` y `TecflixLoadtestCli`: cubre configuración/URLs/perfiles, histogramas y fallos, escenarios HTTP simulados, comparación, reportes JSON/CSV y argumentos. Se añadieron casos para límites IPv4/IPv6 y errores exactos de configuración/CLI; validaciones y cortes temporales del recorrido HTTP; estados y playlists inválidas; reportes vacíos y baseline cero; percentiles, umbrales y cooldowns. El workflow raíz tiene un job dedicado que instala `nlohmann-json`, compila loadtest y ejecuta solo esos tests CTest en macOS con cobertura LLVM. `TECFLIX_COVERAGE=ON` requiere Clang e instrumenta el core y sus consumidores con `-fprofile-instr-generate` y `-fcoverage-mapping`; el job combina `.profraw`, exporta JSON con `llvm-cov`, aplica mínimo 90% con `observability/scripts/check_coverage.py` y sube `coverage.json` como artefacto por 7 días. CI no levanta servicios ni ejecuta carga real. La primera ejecución remota del job aún no está validada.

**Validación local histórica del 2026-11-28 (Arch Linux, GCC 16.2.1, CMake 4.5.1):** build completo del CMake raíz correcto; CTest completo pasó 10/10. Con `--coverage`/gcov, excluyendo cabeceras de STL y nlohmann-json, se midieron 752/813 líneas ejecutadas (92,50%) en los seis `.cpp` de `loadtest/src/`. Por archivo: `cli.cpp` 91,19%, `comparison.cpp` 96,36%, `config.cpp` 98,63%, `metrics.cpp` 98,25%, `report.cpp` 92,86% y `runner.cpp` 86,84%. Esta cifra es local y anterior al job LLVM. El workflow ahora aplica el umbral LLVM de 90%; su primera ejecución remota sigue pendiente.

La validación anterior corresponde al estado previo de la restricción por perfil y no representa el resultado de cobertura LLVM de CI. La primera ejecución del job dedicado debe revisarse en GitHub; no se declara que el umbral haya pasado antes de recibir ese resultado.

**Cobertura de ramas ampliada — pendiente de validación:** el equipo reportó como baseline Linux con Clang 18 435/560 ramas cubiertas (77,68%) y 125 lados sin cubrir, todos en `loadtest/src/`; el job macOS reportó 78,39%. Se agregaron tests focalizados para esos caminos. Estos porcentajes y el inventario son datos reportados por el equipo, no una medición regenerada en esta sesión. El resultado actual, incluido si alcanza 90%, solo puede confirmarse después de compilar, ejecutar CTest y medir en Linux/macOS.

Para repetir la medición Linux desde la raíz del repositorio (Clang, LLVM y Ninja deben estar instalados):

```bash
cmake -S loadtest -B build/cov-loadtest -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON -DTECFLIX_COVERAGE=ON \
  -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_C_COMPILER=clang
cmake --build build/cov-loadtest --parallel 3
cd build/cov-loadtest
rm -f coverage-*.profraw
LLVM_PROFILE_FILE=$PWD/coverage-%p.profraw ctest --output-on-failure
llvm-profdata merge -sparse coverage-*.profraw -o coverage.profdata
llvm-cov export ./tecflix-loadtest-config-tests \
  -object ./tecflix-loadtest-metrics-tests \
  -object ./tecflix-loadtest-runner-tests \
  -object ./tecflix-loadtest-comparison-tests \
  -object ./tecflix-loadtest-report-tests \
  -object ./tecflix-loadtest-cli-tests \
  -instr-profile=coverage.profdata \
  -ignore-filename-regex='_deps|/tests/|/usr/|Developer|third_party' \
  > coverage.json
python3 ../../observability/scripts/check_coverage.py coverage.json --minimum 90
```

En macOS, usa Apple Clang y sustituye los comandos LLVM por `xcrun`; instala `nlohmann-json` con Homebrew:

```bash
brew install nlohmann-json
cmake -S loadtest -B build/cov-loadtest -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON -DTECFLIX_COVERAGE=ON \
  -DCMAKE_PREFIX_PATH="$(brew --prefix nlohmann-json)"
cmake --build build/cov-loadtest --parallel 3
cd build/cov-loadtest
rm -f coverage-*.profraw
LLVM_PROFILE_FILE=$PWD/coverage-%p.profraw ctest --output-on-failure
xcrun llvm-profdata merge -sparse coverage-*.profraw -o coverage.profdata
xcrun llvm-cov export ./tecflix-loadtest-config-tests \
  -object ./tecflix-loadtest-metrics-tests \
  -object ./tecflix-loadtest-runner-tests \
  -object ./tecflix-loadtest-comparison-tests \
  -object ./tecflix-loadtest-report-tests \
  -object ./tecflix-loadtest-cli-tests \
  -instr-profile=coverage.profdata \
  -ignore-filename-regex='_deps|/tests/|/usr/|Developer|third_party' \
  > coverage.json
python3 ../../observability/scripts/check_coverage.py coverage.json --minimum 90
```

Para listar lados sin cubrir, desde `build/cov-loadtest`, usa `llvm-cov show` (o `xcrun llvm-cov show` en macOS) con los mismos seis binarios `-object` y `-instr-profile=coverage.profdata`, añade `-show-branches=count` y filtra:

```bash
llvm-cov show ./tecflix-loadtest-config-tests \
  -object ./tecflix-loadtest-metrics-tests \
  -object ./tecflix-loadtest-runner-tests \
  -object ./tecflix-loadtest-comparison-tests \
  -object ./tecflix-loadtest-report-tests \
  -object ./tecflix-loadtest-cli-tests \
  -instr-profile=coverage.profdata -show-branches=count \
  | grep -B 4 -E 'Branch.*(True: 0|False: 0)'
```

## 6. Topologías locales provisionales

La estrategia V2 de Users es PostgreSQL/Patroni; el default V1 de archivo binario/B-tree no cambia. El Compose de loadtest es un fixture local y mantiene esos volúmenes compartidos. **No modificar ni borrar datos mientras single y dual estén levantados:** Users y Streaming no tienen coordinación interproceso para escrituras. La carga permitida es únicamente `login` y `read-only` contra fixtures preparados. No subir, borrar, transcodificar ni cambiar cuotas/metadata.

Puertos publicados solo en loopback:

| Topología | Users | Metadata | Streaming | Mongo |
|---|---:|---:|---:|---|
| Single | 8081 | 8082 | 8083 | solo red Docker |
| Dual provisional | 8181 | 8182 | 8183 | el mismo contenedor Mongo standalone iniciado por Compose single |

Las comprobaciones de Compose consultan `/health`; Nginx usa healthchecks pasivos. Dual declara explícitamente `users-1/2`, `metadata-1/2` y `streaming-1/2`, todos en el mismo host/volúmenes. Mongo sigue siendo un proceso standalone compartido. El archivo pasa `docker compose config -q`, pero no se ha levantado ni acepta escrituras concurrentes.

Mantén la misma terminal para que los secretos estén disponibles a los dos proyectos. No guardes estos valores en archivos versionados:

```bash
export AUTH_SECRET="$(openssl rand -hex 32)"
export SERVICE_SECRET="$(openssl rand -hex 32)"
```

Desde la raíz, valida configuración y levanta primero single. Usa el flujo autorizado del equipo para crear una cuenta de prueba y un video listo; el mismo Mongo y los volúmenes nombrados se reutilizan al iniciar dual.

```bash
docker compose -p tecflix-loadtest-single \
  -f deploy/loadtest/docker-compose.single.yml config -q
docker compose -p tecflix-loadtest-single \
  -f deploy/loadtest/docker-compose.single.yml up -d --build
docker compose -p tecflix-loadtest-single \
  -f deploy/loadtest/docker-compose.single.yml ps

docker compose -p tecflix-loadtest-dual \
  -f deploy/loadtest/docker-compose.dual.yml config -q
docker compose -p tecflix-loadtest-dual \
  -f deploy/loadtest/docker-compose.dual.yml up -d --build
docker compose -p tecflix-loadtest-dual \
  -f deploy/loadtest/docker-compose.dual.yml ps

for port in 8081 8082 8083 8181 8182 8183; do
  curl --fail "http://127.0.0.1:${port}/health"
done
```

Ambas topologías usan los mismos Dockerfiles, variables de entorno, volúmenes nombrados y Mongo. Single tiene un proceso por API; dual declara dos por API. Nginx publica single en 8081–8083 y dual en 8181–8183. Esta duplicación local solo permite ejercitar login/read-only y no constituye failover físico.

Ejemplo `smoke` read-only contra las dos entradas locales (sustituye los datos de la cuenta/video por los del fixture ya preparado):

```bash
export LOADTEST_USERNAME='cuenta-de-prueba'
export LOADTEST_PASSWORD='contraseña-de-prueba'
export LOADTEST_VIDEO_ID='0123456789abcdef0123456789abcdef'

build/loadtest/tecflix-loadtest \
  --single-users-url http://127.0.0.1:8081 \
  --single-metadata-url http://127.0.0.1:8082 \
  --single-streaming-url http://127.0.0.1:8083 \
  --dual-users-url http://127.0.0.1:8181 \
  --dual-metadata-url http://127.0.0.1:8182 \
  --dual-streaming-url http://127.0.0.1:8183 \
  --scenario read-only --profile smoke --stage-seconds 10 \
  --output performance/results
```

Este resultado y cualquier JSON/CSV generado por el harness se etiqueta **“provisional, solo valida la herramienta”**. No lo presentes como evidencia de rendimiento de una arquitectura V2 dual completa. Detén dual antes de single. `down` conserva los datos; `down -v` elimina fixtures y Mongo:

```bash
docker compose -p tecflix-loadtest-dual \
  -f deploy/loadtest/docker-compose.dual.yml down
docker compose -p tecflix-loadtest-single \
  -f deploy/loadtest/docker-compose.single.yml down
```

## 7. Procedimiento de campaña y evidencia

Este procedimiento compara los dos destinos en una misma invocación del harness: ejecuta single y dual secuencialmente con las mismas etapas, alternando el orden en `capacity`. Todos los destinos de los comandos siguientes son loopback. La topología dual local es **“provisional, solo valida la herramienta”**: solo Metadata tiene dos réplicas; Users y Streaming tienen una. No usar estos resultados como evidencia de HA ni de cumplimiento de dos instancias por API. La decisión 9 continúa bloqueando una topología dual completa.

### 7.1 Preparación y registro

Compila el ejecutable antes de iniciar la campaña:

```bash
cmake -S loadtest -B build/loadtest -DBUILD_TESTING=ON
cmake --build build/loadtest --parallel
ctest --test-dir build/loadtest --output-on-failure
```

Levanta el stack de Grafana/Prometheus si se tomarán capturas:

```bash
docker compose -f observability/stack/docker-compose.yml up -d
```

Usa el procedimiento de la sección 6 para validar y levantar Compose single y dual; crea/prepara la cuenta autorizada y el video listo mediante el flujo del equipo antes de iniciar dual. No inventes ni reutilices credenciales de producción. Exporta las credenciales de prueba en la misma terminal, sin escribirlas en archivos:

```bash
export LOADTEST_USERNAME='cuenta-local-autorizada'
export LOADTEST_PASSWORD='contraseña-local'
```

Para los comandos `read-only`, exporta el ID real de un video `ready`, de 32 caracteres hexadecimales minúsculos:

```bash
export LOADTEST_VIDEO_ID='ID_REAL_DE_32_CARACTERES_HEXADECIMALES'
```

El texto `ID_REAL_DE_32_CARACTERES_HEXADECIMALES` es un marcador y no es un ID válido: reemplázalo antes de ejecutar. No se imprime ni se registra la contraseña. Mantén JSON, CSV, capturas y notas bajo `performance/results/`. Esa carpeta se versiona: es la evidencia que pide el PDF (nunca guardes ahí credenciales ni tokens).

Registra el entorno una vez por campaña, antes de correr perfiles. La salida no incluye variables de credenciales:

```bash
CAMPAIGN_UTC="$(date -u +%Y%m%dT%H%M%SZ)"
mkdir -p performance/results/grafana
{
  printf 'campaign_utc=%s\n' "$CAMPAIGN_UTC"
  printf 'commit='
  git rev-parse HEAD
  printf 'git_status:\n'
  git status --short
  printf 'host:\n'
  uname -a
  lscpu
  free -h
  printf 'toolchain:\n'
  g++ --version
  cmake --version
  ninja --version
  docker --version
  docker compose version
  printf 'compose_single:\n'
  docker compose -p tecflix-loadtest-single \
    -f deploy/loadtest/docker-compose.single.yml ps
  printf 'compose_dual:\n'
  docker compose -p tecflix-loadtest-dual \
    -f deploy/loadtest/docker-compose.dual.yml ps
} > "performance/results/environment-${CAMPAIGN_UTC}.txt" 2>&1
```

Anota además, sin secretos: referencia de la cuenta/video fixture, conteo de procesos 1x1x1 o 2x2x2, etiquetas e imágenes, fechas UTC, escenario, perfil, `max-vus`, duración, cooldown, umbrales, commit y ruta del reporte. El JSON contiene `profile`, `scenario`, destinos, etapas, concurrencia, métricas, `capacity_stop` y `comparison_status`; conserva juntos `comparison.json` y `comparison.csv` de cada `run-*`. No edites los archivos crudos. Si cambias un parámetro, anótalo antes de mirar resultados.

Usa una fila por invocación; duplica la plantilla para las seis corridas y no pongas credenciales, tokens ni el ID del video:

| Inicio UTC | Fin UTC | Commit | Host/toolchain | Escenario/perfil | VUs/etapa/cooldown | Umbrales | Fixture (referencia no secreta) | Código salida | Ruta JSON/CSV | Estado/observaciones |
|---|---|---|---|---|---|---|---|---:|---|---|
|  |  |  |  |  |  |  |  |  |  |  |

### 7.2 Ejecuciones pareadas

Los números de abajo son los defaults actuales del CLI para que la secuencia sea reproducible, no objetivos de capacidad ni SLO: login usa máximo 10 VUs, `read-only` máximo 20; smoke/fixed usan etapas de 10 s y cooldown 0; capacity usa etapas de 30 s y cooldown 15 s. Para capacity se fijan explícitamente los umbrales acordados: fallos >1% o p95 >2000 ms. Registra cualquier override. El harness completa single y dual en cada etapa antes de decidir parar.

Define dos funciones; ambas apuntan exclusivamente a los puertos locales single (8081–8083) y dual (8181–8183). `run_timed` registra hora UTC y código de salida de cada invocación:

```bash
set -euo pipefail

run_login() {
  local profile="$1" max_vus="$2" stage_seconds="$3" cooldown_seconds="$4"
  build/loadtest/tecflix-loadtest \
    --single-users-url http://127.0.0.1:8081 \
    --dual-users-url http://127.0.0.1:8181 \
    --scenario login --profile "$profile" \
    --max-vus "$max_vus" --stage-seconds "$stage_seconds" \
    --cooldown-seconds "$cooldown_seconds" \
    --max-failure-percent 1 --max-p95-ms 2000 \
    --output performance/results
}

run_read_only() {
  local profile="$1" max_vus="$2" stage_seconds="$3" cooldown_seconds="$4"
  build/loadtest/tecflix-loadtest \
    --single-users-url http://127.0.0.1:8081 \
    --single-metadata-url http://127.0.0.1:8082 \
    --single-streaming-url http://127.0.0.1:8083 \
    --dual-users-url http://127.0.0.1:8181 \
    --dual-metadata-url http://127.0.0.1:8182 \
    --dual-streaming-url http://127.0.0.1:8183 \
    --scenario read-only --profile "$profile" \
    --max-vus "$max_vus" --stage-seconds "$stage_seconds" \
    --cooldown-seconds "$cooldown_seconds" \
    --max-failure-percent 1 --max-p95-ms 2000 \
    --output performance/results
}

run_timed() {
  local label="$1"
  shift
  local status=0
  printf 'RUN_START label=%s utc=%s\n' "$label" "$(date -u +%FT%TZ)"
  "$@" || status=$?
  printf 'RUN_END label=%s exit_code=%s utc=%s\n' \
    "$label" "$status" "$(date -u +%FT%TZ)"
  return "$status"
}

run_timed login-smoke run_login smoke 1 10 0
run_timed login-fixed run_login fixed 10 10 0
run_timed login-capacity run_login capacity 10 30 15

run_timed read-only-smoke run_read_only smoke 1 10 0
run_timed read-only-fixed run_read_only fixed 20 10 0
run_timed read-only-capacity run_read_only capacity 20 30 15
```

`read-only` necesita una cuenta y un video listo accesibles desde ambas entradas; solo hace el recorrido de lectura definido en la sección 3. No subas, borres ni transcodifiques videos durante esta campaña. `login` ejercita autenticaciones repetidas. La ejecución local dual conserva la marca **“provisional, solo valida la herramienta”**: declara dos procesos por API, pero comparte estado local sin coordinación y no representa dos máquinas.

### 7.3 Capturas de Grafana

Dashboard: `http://localhost:3000/d/tecflix-system/tecflix-system-overview`. Para cada invocación pareada, selecciona el rango UTC que cubra su inicio y fin, deja anotados los filtros Servicio/Instancia y conserva capturas de los paneles cuando tengan datos. Guarda imágenes en `performance/results/grafana/`; anota `sin-datos` cuando el panel no tenga serie.

Limitación de observabilidad de esta topología: el Prometheus actual consulta health solo en 8081–8083 (single), no en los puertos dual 8181–8183. Además, los Dockerfiles de carga compilan las APIs con telemetría real desactivada. Por tanto, el dashboard actual no ofrece una comparación métrica de requests single/dual para estas imágenes. Captura los paneles solo como contexto; anota `sin datos` cuando corresponda, no lo conviertas en cero. La fuente cuantitativa del harness son los JSON/CSV; las métricas de Grafana son correlativas y no demuestran causalidad.

La Fase 6 entrega el protocolo y los comandos, no texto del paper ni resultados. No se ejecutó smoke en este entorno; el equipo debe realizar las campañas autorizadas localmente y conservar las salidas reales.

## 8. Mantenimiento con nuevos prompts

Cuando un prompt agregue una decisión o cambie el alcance:

1. Actualizar **Agent memory** y los requisitos/criterios de `SPEC_LOADTEST.md`.
2. Actualizar esta guía con el comportamiento real, la razón de diseño y la forma validada de usarlo.
3. Si aún no hay código, dejarlo indicado como propuesta o pendiente, nunca como funcionalidad existente.
4. Al modificar código, verificar la ruta funcional implicada y actualizar los comandos y resultados que la documentación presenta.
