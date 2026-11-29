# Cierre técnico de Tecflix V2 · 28 de noviembre de 2026

Rama `V2_Single_Point_Failure`. [GitHub Actions V2 #7](https://github.com/Valverde11/Tecflix/actions/runs/46206071776) terminó en verde para `6db0861`, incluido `linux-arm64`. La VM verificó el manifiesto SHA256 del paquete extraído. La evidencia más reciente separa el failover real de usuarios entre equipos, la recuperación de streaming dentro de Ubuntu y el relevo pendiente de almacenamiento.

| Objetivo | Estado | Evidencia verificable y condición pendiente |
|---|---|---|
| Usuarios Mac + Ubuntu | COMPLETO para caída de API | Registro en macOS, login en Ubuntu, cuota idempotente de 400 bytes, 6/6 por Ubuntu durante la caída y reincorporación del Mac. Login por HAProxy a los 4,785 s. [Evidencia](EVIDENCIA_USUARIOS_Y_STREAMING_HA.md) |
| Streaming Mac + Ubuntu | PARCIAL | Ubuntu recuperó FFmpeg real, decodificó 320 cuadros y conservó el HLS y la cuota al volver el escritor. El control de identidad rechazó los discos separados. Falta una prueba positiva del volumen compartido, bloqueo bidireccional y fencing ante partición. [Evidencia](EVIDENCIA_USUARIOS_Y_STREAMING_HA.md) |
| Infraestructura sin SPOF físico | BLOQUEADO | Mayoría MongoDB, Patroni-etcd, dos entradas y receptores de telemetría cuentan con pruebas de procesos. Faltan dominios independientes, disco replicado, entrada estable y observador externo. [Matriz y secuencia de aceptación](MATRIZ_SPOF_FISICOS.md) |
| Cinco mejoras de rendimiento | COMPLETO en el laboratorio | Cinco índices independientes, 30 corridas sobre tráfico HTTP real, integridad de respuestas y elección con los cinco índices. Aplicarlos en otras bases es una operación posterior. [Resultados](RENDIMIENTO_5_MEJORAS.md) |
| Entrega Linux ARM64 | PARCIAL en la VM | Actions publicó el paquete. Usuarios y streaming arrancaron y pasaron pruebas funcionales en Ubuntu 26.04.1. En esta VM, `ldd` del paquete compilado para 24.04 indicó que a metadata le faltan `libmongoc-1.0.so.0`, `libbson-1.0.so.0` y `libutf8proc.so.3`. No se instalaron bibliotecas. [Uso](README_BINARIOS_LINUX_ARM64.md) |

## Bitácora de la fase anterior a 6db0861

| Comando o archivo | Resultado de este ciclo |
|---|---|
| `git status --short --branch`, `git log -1`, `docker version`, `docker ps`, sondas GET y consulta de catálogo | Checkout y datos activos identificados. Sin cambios preparados al inicio. SSH BatchMode 255. [Inventario](EVIDENCIA_USUARIOS_Y_STREAMING_HA.md) |
| `tecflix_v2_functional_lab.py --docker-proxy --skip-browser` bajo el fixture PostgreSQL | Código 0 tanto en la primera prueba como en la aceptación final con el reintento de cuota por proxy. Log final `build/v2-cierre-apis-final.log`. Arranque de usuarios sobre PostgreSQL en 8081 preparado en `scripts/tecflix_v2_run_users.sh`. |
| `tecflix_v2_catalog_benchmark.py` y `tecflix_v2_mongo_replica_lab.py --catalog-indexes` | Ambos salieron 0. JSON por corrida en esta carpeta y log `build/v2-cierre-indexes-failover.log`. |
| `bash scripts/tecflix_v2_arm_drivers.sh PREFIX`, `bash scripts/tecflix_v2_arm_release.sh PREFIX` | Primer intento falló cuando el instalador upstream de mongocxx intentó escribir un manifiesto en el checkout de solo lectura. Se deshabilitó ese target de desinstalación. Nuevo ciclo completo con código 0 en Ubuntu. Log `build/cierre-arm/native-validation-2.log`. |
| `build/cierre-arm/tecflix-v2-linux-aarch64.tar.gz` | SHA256 `f16f1ca8adb9bb2aa58e5dea6109e6161b4d3f567618afe49909db243bb75d84`. Clang 18.1.3, CMake 3.28.3, libpq 16.15, libmongoc 1.26.0. Hubo una advertencia de alineación en el código de bsoncxx 3.10.2 durante la compilación. |
| Pruebas dirigidas de herramientas | `python3 -m unittest discover -s tests -p 'test_tecflix_v2_tools.py'` pasó 10/10. Verificación local del supervisor SSH con stdin cerrado y marcador de volumen ajeno, código 0. La autenticación de la VM sigue pendiente. |
| Verificación de CI | YAML parseado y jobs previos comparados con HEAD. Se añade `linux-arm64`, con caché por contenido del script de drivers y publicación tras el smoke. `bash -n`, compilación de sintaxis Python y `git diff --check` pasaron. |

Se conservaron las mediciones aprobadas de líneas: usuarios 91,76 % (276/276 CTest), metadata 92,98 % (86/86), streaming 92,01 % (5/5) y web 97,72 % (310 pruebas). Se omitieron las suites masivas de cobertura, Playwright y el laboratorio Patroni sin cambios. Las comparaciones usan el cliente de la rama SPOF; se inspeccionó `origin/Load-test` sin integrar la rama ni contactar a terceros.

## Pendientes operativos vigentes

La carpeta compartida por 9p y bindfs permite escritura desde ambos equipos, pero falló la exclusión entre escritores. El 29-11-2026 quedó pendiente disponer de dos montajes cliente de un export NFS privado y comprobar su comportamiento. El recurso debe superar el control de identidad y bloqueo antes de probar Mac → Ubuntu → Mac. El control positivo de un volumen estando ambos equipos conectados tampoco demuestra fencing durante una partición. Para cerrar el requisito físico se necesitan dominios independientes para las mayorías, almacenamiento replicado, autoridad de fencing independiente, entrada con failover y observador externo. El Mac hospeda la VM. [Evidencia detallada y comandos](EVIDENCIA_USUARIOS_Y_STREAMING_HA.md)
