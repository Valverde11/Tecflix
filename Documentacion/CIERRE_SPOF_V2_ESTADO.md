# Cierre técnico de Tecflix V2 · 28 de noviembre de 2026

Rama `V2_Single_Point_Failure`, base `55e4d27`. Los cambios de esta entrega están en el árbol de trabajo. [GitHub Actions V2 #6](https://github.com/Valverde11/Tecflix/actions/runs/46199649479) concluyó con éxito para esa base. Su workflow invoca la unión LCOV por ejecutable de streaming. El job ARM64 de esta entrega aún requiere publicación autorizada.

| Objetivo | Estado | Evidencia verificable y condición pendiente |
|---|---|---|
| Usuarios Mac + Ubuntu | PARCIAL | Registro en A, login en B, cuota idempotente y retorno por HAProxy en el Mac. Falta ejecutar la misma secuencia con B dentro de la VM. [Evidencia](EVIDENCIA_USUARIOS_Y_STREAMING_HA.md) |
| Streaming Mac + Ubuntu | PARCIAL | HLS byte a byte, recuperación de FFmpeg, cuota y regreso de A probados con almacenamiento local. Falta el volumen entre sistemas, su fencing y la prueba remota. [Evidencia](EVIDENCIA_USUARIOS_Y_STREAMING_HA.md) |
| Infraestructura sin SPOF físico | BLOQUEADO | Mayoría MongoDB, Patroni-etcd, dos entradas y receptores de telemetría cuentan con pruebas de procesos. Faltan dominios independientes, disco replicado, entrada estable y observador externo. [Matriz y secuencia de aceptación](MATRIZ_SPOF_FISICOS.md) |
| Cinco mejoras de rendimiento | COMPLETO en el laboratorio | Cinco índices independientes, 30 corridas sobre tráfico HTTP real, integridad de respuestas y elección con los cinco índices. Aplicarlos en otras bases es una operación posterior. [Resultados](RENDIMIENTO_5_MEJORAS.md) |
| Entrega Linux ARM64 | PARCIAL | Se construyó el paquete Release nativo en Ubuntu 24.04 ARM64 de Docker Desktop. Tres ELF con dependencias resueltas, SHA256 correcto y tres HTTP 200 desde el paquete extraído. Falta producir el artefacto en una nueva ejecución de Actions y descargarlo y arrancarlo en la VM del curso. [Uso](README_BINARIOS_LINUX_ARM64.md) |

## Bitácora y decisiones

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

Para cerrar la entrega faltan acceso SSH no interactivo, autorización para procesos temporales y reenvíos, binarios nativos disponibles en la VM y rutas compatibles del volumen. Para demostrar continuidad física también se necesitan hosts A/B/C realmente independientes, almacenamiento replicado, mecanismo de fencing, dirección de entrada con failover y cliente de prueba externo. Deben autorizarse por separado la publicación de la rama y las pruebas de pérdida de un dominio físico.
