# Cierre técnico de Tecflix V2 · actualización 29 de noviembre de 2026

Rama `V2_Single_Point_Failure`. [GitHub Actions V2 #7](https://github.com/Valverde11/Tecflix/actions/runs/46206071776) terminó en verde para `6db0861`, incluido `linux-arm64`. La VM verificó el manifiesto SHA256 del paquete extraído. La evidencia más reciente separa el failover real de usuarios entre equipos, la recuperación de streaming dentro de Ubuntu y el relevo pendiente de almacenamiento.

| Objetivo | Estado | Evidencia verificable y condición pendiente |
|---|---|---|
| Users en dos nodos | PARCIAL | La evidencia histórica confirma failover de API entre macOS y una VM Ubuntu, pero ambos comparten host físico. Se elige PostgreSQL/Patroni como fuente V2 por el repositorio y la operación idempotente existentes; no se ha desplegado el backend en dos dominios físicos. V1 conserva `file`/B-tree por defecto. [Evidencia](EVIDENCIA_USUARIOS_Y_STREAMING_HA.md) |
| Metadata en dos nodos | PARCIAL | Hay laboratorio de replica set y rutas de conexión configurables. La configuración de ejecución debe usar URI multi-host, `replicaSet`, `w=majority` y journal; no se validó en dos dominios físicos en esta sesión. |
| Streaming en dos nodos | PENDIENTE | Recuperación de proceso dentro de Ubuntu está documentada. NFS no pasó aún prueba positiva de identidad y locking bidireccional; no hay fencing ante partición. No habilitar escrituras en dos instancias. [Evidencia](EVIDENCIA_USUARIOS_Y_STREAMING_HA.md) |
| Entrada y SPOF físico | PENDIENTE | Mac y VM comparten energía/hipervisor; falta host independiente, segundo proxy con endpoint estable/VIP o balanceador externo, almacenamiento replicado y observador externo. [Matriz y aceptación](MATRIZ_SPOF_FISICOS.md) |
| Cinco oportunidades de rendimiento | PARCIAL | Se documentan cinco índices y un benchmark HTTP sintético; el dashboard V1 no desglosa consultas/índices y no se midieron CPU/RSS en esas ventanas. No atribuir a Grafana mejoras por índice. [Resultados y límites](RENDIMIENTO_5_MEJORAS.md) |
| Entrega Linux ARM64 | PARCIAL | Actions publicó un paquete en evidencia histórica. La VM reportó dependencias runtime faltantes para Metadata (`libmongoc`, `libbson`, `libutf8proc`); falta instalar/verificar el mecanismo de dependencias en el target ARM64. [Uso](README_BINARIOS_LINUX_ARM64.md) |

## Diagnóstico local de este ciclo

El 2026-11-29, en Linux x86_64, se compilaron loadtest, Streaming, Users, Metadata y Web. CTest local: Streaming 11/11; Users 275/276 (falla `UsersStartup`); Metadata Mongo 84/86 (fallan `MongoRepository` y `MetadataStartup` porque el fixture invoca `mongod`, ausente en PATH); loadtest 6/6 antes de la ampliación de p99. La web pasó lint/build y 310/310 Vitest. Playwright no inició por falta de Chromium.

Cobertura de líneas medida en builds LLVM aislados: Users 88.54% (modo B-tree, 275 tests; `UsersStartup` excluido del perfil); Metadata 88.50% (modo memoria, sin Mongo); Streaming 90.82%; Web 97.72%. Loadtest antes de los cambios actuales: líneas 97.00%, funciones 100.00%, regiones 96.50%, branches 89.49%; el gate de branches falla. Evidencia local y logs ignorados por Git: `build/diagnostico.md` y `build/diagnostic/`.

Compose dual se amplió a dos procesos por API para pruebas locales de `login`/`read-only`; `docker compose config -q` pasó. No se levantó y no se ejecutó carga real. La etiqueta provisional se conserva porque comparte Mongo/volúmenes en un solo host y no coordina escrituras.

## Bitácora de la fase anterior a 6db0861

| Comando o archivo | Resultado de este ciclo |
|---|---|
| `git status --short --branch`, `git log -1`, `docker version`, `docker ps`, sondas GET y consulta de catálogo | Checkout y datos activos identificados. Sin cambios preparados al inicio. SSH BatchMode 255. [Inventario](EVIDENCIA_USUARIOS_Y_STREAMING_HA.md) |
| `tecflix_v2_functional_lab.py --docker-proxy --skip-browser` bajo el fixture PostgreSQL | Código 0 tanto en la primera prueba como en la aceptación final con el reintento de cuota por proxy. Log final `build/v2-cierre-apis-final.log`. Arranque de usuarios sobre PostgreSQL en 8081 preparado en `scripts/tecflix_v2_run_users.sh`. |
| `tecflix_v2_catalog_benchmark.py` y `tecflix_v2_mongo_replica_lab.py --catalog-indexes` | Ambos salieron 0. JSON por corrida en esta carpeta y log `build/v2-cierre-indexes-failover.log`. |
| `bash scripts/tecflix_v2_linux_drivers.sh PREFIX`, `bash scripts/tecflix_v2_linux_release.sh PREFIX` | Primer intento falló cuando el instalador upstream de mongocxx intentó escribir un manifiesto en el checkout de solo lectura. Se deshabilitó ese target de desinstalación. Nuevo ciclo completo con código 0 en Ubuntu. Log `build/cierre-arm/native-validation-2.log`. |
| `build/cierre-arm/tecflix-v2-linux-aarch64.tar.gz` | SHA256 `f16f1ca8adb9bb2aa58e5dea6109e6161b4d3f567618afe49909db243bb75d84`. Clang 18.1.3, CMake 3.28.3, libpq 16.15, libmongoc 1.26.0. Hubo una advertencia de alineación en el código de bsoncxx 3.10.2 durante la compilación. |
| Pruebas dirigidas de herramientas | `python3 -m unittest discover -s tests -p 'test_tecflix_v2_tools.py'` pasó 10/10. Verificación local del supervisor SSH con stdin cerrado y marcador de volumen ajeno, código 0. La autenticación de la VM sigue pendiente. |
| Verificación de CI | YAML parseado y jobs previos comparados con HEAD. Se añade `linux-arm64`, con caché por contenido del script de drivers y publicación tras el smoke. `bash -n`, compilación de sintaxis Python y `git diff --check` pasaron. |

Se conservaron las mediciones aprobadas de líneas: usuarios 91,76 % (276/276 CTest), metadata 92,98 % (86/86), streaming 92,01 % (5/5) y web 97,72 % (310 pruebas). Se omitieron las suites masivas de cobertura, Playwright y el laboratorio Patroni sin cambios. Las comparaciones usan el cliente de la rama SPOF; se inspeccionó `origin/Load-test` sin integrar la rama ni contactar a terceros.

## Pendientes operativos vigentes

La carpeta compartida por 9p y bindfs permite escritura desde ambos equipos, pero falló la exclusión entre escritores. El 29-11-2026 quedó pendiente disponer de dos montajes cliente de un export NFS privado y comprobar su comportamiento. El recurso debe superar el control de identidad y bloqueo antes de probar Mac → Ubuntu → Mac. El control positivo de un volumen estando ambos equipos conectados tampoco demuestra fencing durante una partición. Para cerrar el requisito físico se necesitan dominios independientes para las mayorías, almacenamiento replicado, autoridad de fencing independiente, entrada con failover y observador externo. El Mac hospeda la VM. [Evidencia detallada y comandos](EVIDENCIA_USUARIOS_Y_STREAMING_HA.md)
