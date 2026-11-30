# SPEC_LOADTEST.md — Especificación de pruebas de carga

Este documento define el alcance y las decisiones para las pruebas de carga de Tecflix. Complementa [`../SPEC.md`](../SPEC.md) y `SPEC_DASHBOARD.md`; si hay una contradicción, prevalece `../SPEC.md`. Es la fuente detallada del componente loadtest.

**Estado al 2026-11-29:** el ejecutable actual implementa `login` y `read-only`, perfiles `smoke`/`fixed`/`capacity`, comparación y reportes JSON/CSV. En este ciclo el Compose dual se actualizó para declarar dos procesos por API y su `config -q` pasó; no se levantó. Aún no implementa catálogo, reproducción y subida como escenarios independientes ni muestreo CPU/RAM. La topología sigue provisional: corre en un host, reutiliza Mongo standalone y volúmenes locales sin coordinación de escrituras. En la validación LLVM previa al cambio, 6/6 CTest pasaron; líneas 97.00%, funciones 100.00%, regiones 96.50%, branches 89.49%, por lo que el gate de 90% falló. Los tests focales de configuración/reporte del cambio actual pasan 2/2; la suite completa/cobertura deben repetirse. No se han ejecutado campañas single/dual.
**Alcance objetivo:** comparar escenarios concurrentes de login, catálogo paginado, reproducción HLS y subida con cuota, sin cambiar la lógica de negocio de las APIs.

## 1. Objetivo

Medir el comportamiento de Tecflix bajo usuarios concurrentes y obtener evidencia reproducible para:

1. Identificar degradación y rechazos con latencia, throughput de respuestas correctas y tasa de errores.
2. Comparar un despliegue de una instancia con otro de dos instancias detrás de un balanceador.
3. Facilitar la correlación con dashboard y recursos del host. El ejecutable actual no consulta Prometheus ni recoge CPU/RAM; hasta implementar y validar un colector, esos datos deben adjuntarse como series crudas independientes y no como métricas del runner.

La sección 4.3 de `../SPEC.md` requiere comparar uno y dos servidores. El runner existente es C++17 y se conserva como base; los cambios de alcance se implementarán y validarán antes de declarar los escenarios completos.

## 2. Alcance y límites

### Incluido

- Escenarios concurrentes `login`, `catalog`, `playback` y `upload`; `read-only` puede conservarse como alias de recorrido funcional.
- Comparación pareada de dos configuraciones de servicios, denominadas `single` y `dual`, usando la misma concurrencia y duración por etapa.
- Métricas por ruta de solicitudes, códigos HTTP, fallos y p50/p95/p99; resumen de throughput exitoso, tasa de error y respuestas 429/503.
- Muestreo de CPU y RAM de cada instancia durante las mismas ventanas; identificar herramienta, intervalo y nombres de contenedor/host. Si no está disponible, marcarlo como limitación, no estimarlo.
- Reportes de comparación en JSON y CSV, incluyendo configuración de destinos, métricas por etapa/ruta, diferencias entre topologías y fallos observados.
- Documentación de condiciones, resultados y limitaciones para que las comparaciones sean interpretables.

### Fuera de alcance inicial

- Cambiar la lógica de las APIs o el sistema de observabilidad para mejorar artificialmente los resultados.
- Probar una instancia o servicio de terceros sin autorización.
- Borrar o alterar datos compartidos del equipo durante una ejecución.
- Ejecutar subidas contra datos compartidos, producción o una cuota no desechable.
- Afirmar límites universales a partir de una sola máquina o una topología que no cumple la duplicación por API.

## 3. Requisitos

1. Implementar el generador y sus pruebas en C++17 bajo `loadtest/`; compilar con CMake y usar las dependencias disponibles en el proyecto (cpp-httplib vendorizado, nlohmann-json y Threads).
2. Admitir cuatro escenarios medidos: `login` contra Users, `catalog` con paginación/orden en Metadata, `playback` con manifiesto y segmentos HLS, y `upload` con cuota/transcodificación. Cada uno valida las respuestas funcionales, no solo el código HTTP.
3. Admitir `smoke` (1 usuario virtual), `fixed` (máximo configurado) y `capacity` (niveles crecientes, limitados al máximo configurado).
4. Usar una rampa objetivo de 1, 8, 32, 64 y 128 VUs, recortada por `--max-vus` y límites seguros acordados con el equipo. Las etapas duran 1–300 s. El tope actual de login 50 no satisface la rampa completa y queda pendiente de ajustar/probar antes de una campaña.
5. Admitir solo destinos HTTP sin ruta, query ni credenciales integradas. El perfil `smoke` solo puede apuntar a hosts locales o privados y debe rechazar hosts externos incluso si aparecen en `LOADTEST_ALLOWED_HOSTS`, para evitar tráfico remoto accidental. En los perfiles `fixed` y `capacity`, un host externo requiere hostname exacto en `LOADTEST_ALLOWED_HOSTS` y autorización explícita.
6. Leer credenciales de variables de entorno. `playback` requiere un video listo con ID hexadecimal minúsculo de 32 caracteres. `upload` requiere un usuario, cuota y filesystem/DB desechables reservados para la ejecución.
7. `catalog` valida orden/paginación; `playback` lee estado, manifiesto y al menos un segmento real; `upload` valida aceptación, cuota, transición de transcodificación, metadata y lectura del contenido. `/health` solo sirve de preflight, no como carga funcional.
8. Comparar los mismos escenarios y niveles de carga para `single` y `dual`; alternar cuál topología se ejecuta primero entre niveles y respetar los tiempos de enfriamiento configurados.
9. Contabilizar fallos no 2xx, errores de red y cuerpos inválidos; reportar 429/503 aparte. El throughput exitoso cuenta solo respuestas que pasan todas las validaciones del escenario.
10. Mantener el criterio `capacity`: fallos estrictamente mayores al límite o p95 estrictamente mayor al límite en cualquiera de las topologías. Defaults actuales 1%/2000 ms; terminar el par antes de parar y registrar nivel/topología/métrica/valor. P99 se informa, no sustituye silenciosamente el umbral p95.
11. Permitir `upload` solo en entorno completamente desechable. Si no se puede garantizar aislamiento y limpieza verificable de cuota, Mongo y archivos, el escenario se declara bloqueado y no se ejecuta.
12. Compilar y probar el generador en un job CI dedicado, medir cobertura LLVM del componente y aplicar mínimo de 90%; nunca ejecutar carga real en CI. El job publica el reporte JSON de cobertura como artefacto.
13. Las corridas `smoke` son exclusivamente locales/privadas; nunca ejecutarlas contra hosts externos.
14. Mantener credenciales, secretos, videos, quarantine y resultados voluminosos fuera del control de versiones.
15. La topología que no tenga dos instancias seguras de Users, Metadata y Streaming se etiqueta **“provisional, solo valida la herramienta”** en Compose, guía y reportes. No equivale al requisito dual.
16. Documentar campañas manuales y reproducibles; registrar parámetros, commit, binarios, dataset, máquina/host, ventana UTC, JSON/CSV, recursos CPU/RAM y capturas dashboard. No ejecutar cargas reales en CI ni redactar el paper con IA.
17. El load test soporta solo Linux y macOS; Windows está fuera de alcance.

## 4. Criterios de aceptación

- El ejecutable C++ se compila y sus pruebas CMake/CTest cubren configuración, argumentos del CLI, métricas, escenarios HTTP, reportes y comparación; CI publica/verifica cobertura del componente.
- Se puede ejecutar cada escenario contra destinos autorizados con credenciales desde el entorno.
- El reporte JSON y CSV distingue perfil, escenario, destino, etapas, concurrencia, duración, p50/p95/p99, throughput de respuestas válidas, fallos y 429/503. Añadir CPU/RAM crudos asociados a ventana y topología.
- La comparación mantiene el mismo escenario y carga para las dos configuraciones; en `capacity` completa ambas antes de detenerse al detectar fallos.
- Para `capacity`, los límites por defecto son estrictamente >1% de fallos o >2000 ms de p95 en cualquiera de las topologías; `--max-failure-percent` y `--max-p95-ms` validan y reemplazan esos límites.
- El job exige 90% de líneas y branches conforme al gate configurado; la carga real nunca se ejecuta en CI. La validación local de 2026-11-29 pasa líneas pero no branches (89.49%).
- La documentación explica limitaciones y no atribuye causalidad a métricas que solo sean correlativas.
- El perfil `capacity` usa umbrales explícitos y configurables de fallos/p95, e identifica en el reporte la primera etapa degradada y el criterio que la degradó.
- La guía contiene comandos repetibles por perfil/escenario para la comparación local, indica metadatos y capturas a conservar, declara límites de Prometheus/Grafana y no afirma resultados no ejecutados.
- Las pruebas de carga reales son manuales y locales; CI solo compila y ejecuta pruebas automatizadas con cobertura, sin generar tráfico hacia servicios.

## 5. Decisiones acordadas y estado de implementación

| # | Decisión acordada | Motivo | Estado |
|---|---|---|---|
| 1 | C++ `tecflix-loadtest`; k6 descartado para esta entrega. | Mantener la pila de los servicios, evitar dependencias externas y producir reportes JSON propios. | Implementado: CLI C++ y pruebas de componente existentes. |
| 2 | Nginx en Docker; Compose separado para single y dual, con balanceo pasivo. | Comparar uno y dos procesos por API bajo la misma carga. | Compose dual declara ahora dos procesos por API y pasa validación de configuración; no se ha levantado ni valida HA física. |
| 3 | Balancear Users, Metadata y Streaming; excluir la aplicación web. | El requisito V2 pide redundancia en APIs, no en frontend. | Dos procesos por API en Compose local; estado compartido sin coordinación de escritura, Mongo standalone y un solo host: provisional solo para login/read-only. |
| 4 | Rampa objetivo 1, 8, 32, 64, 128 VUs; etapas máximo 300 s; `--max-vus` limita la carga. | Explorar el punto de degradación con pasos reproducibles y autorizados. | Pendiente: el runner actual usa límites/niveles distintos; no se ejecuta carga real hasta actualizar y validar el contrato. |
| 5 | Capacity se degrada si fallos >1% o p95 >2000 ms en cualquiera de las topologías. Añadir `--max-failure-percent` y `--max-p95-ms`, y reportar etapa/criterio de parada. | No detener por errores aislados; definir un punto de degradación reproducible y ajustable. | Implementado: defaults, overrides validados, par completo y criterio/etapa en JSON. |
| 6 | Incluir login, catálogo, playback y upload. Upload solo con datos desechables y coste de transcodificación reportado separadamente. | La rúbrica pide el flujo completo; los riesgos de datos se controlan con aislamiento, no omitiendo el requisito. | Login/read-only implementados; catalog/playback/upload como escenarios y p99/success-throughput pendientes. |
| 7 | CI compila loadtest y corre sus tests con cobertura LLVM mínima de 90%; cargas reales solo locales, no en CI. | Verificar el componente y publicar evidencia de cobertura sin generar carga contra servicios en pipelines. | Implementado: job raíz dedicado, cobertura LLVM, verificación al 90% y artefacto JSON; primera ejecución remota pendiente. |
| 8 | Smoke solo puede usar destinos locales/privados, aunque un host externo aparezca en la allowlist; `fixed` y `capacity` conservan la allowlist para entornos autorizados. | Evitar que una corrida de humo toque un host externo por error. | Implementado en CLI y cubierto por tests enfocados; compilación y CTest de este cambio pendientes de validación local. |
| 9 | V2 Users usa PostgreSQL/Patroni como fuente compartida; V1 conserva archivo binario/B-tree por defecto. Streaming necesita almacenamiento compartido y fencing antes de subir o duplicar escrituras. | Aprovechar el repositorio PostgreSQL e idempotencia ya existentes sin cambiar el comportamiento V1; impedir doble escritor de medios. | Elección documental hecha. Despliegue en dos dominios físicos y fencing de Streaming pendientes; la topología local sigue provisional. |
| 10 | Documentar método y datos crudos reproducibles para campañas locales; no redactar el paper ni presentar la topología parcial como HA. | Permitir que el equipo produzca evidencia verificable sin inventar resultados ni confundir correlación con causalidad. | Procedimiento y plantilla de registro documentados en Fase 6; campañas reales pendientes del equipo. |
| 11 | El load test soporta solo Linux y macOS; Windows está fuera de alcance. | Limitar el soporte del ejecutable y sus herramientas a las plataformas CI/locales previstas. | Decisión acordada; CI de compilación/CTest en Linux queda como propuesta, pendiente de aprobación. |

### Escenarios actuales y requeridos

- **Read-only:** obtiene token con `POST /api/auth/login` durante preparación (fuera de la etapa medida); por iteración consulta `GET /api/users/me`, `GET /api/users/:id/quota`, `GET /api/metadata/videos?page=1&page_size=20&mine=true`, `GET /api/metadata/videos/:id`, `GET /api/videos/:id`, `GET /api/videos/:id/index.m3u8` y un `GET /api/videos/:id/segments/:segment` descubierto en el manifiesto. El manifiesto debe incluir un segmento con formato `segment_#####.ts`; el estado de streaming debe ser `ready`. Las demás rutas se contabilizan como fallo ante respuesta no 2xx, sin validar el contenido de su respuesta.
- **Login (implementado):** repite `POST /api/auth/login` y valida HTTP 200 más token string no vacío.
- **Read-only (implementado):** realiza las rutas funcionales indicadas arriba, sin mutaciones.
- **Catalog (pendiente como escenario independiente):** pagina y ordena usando el contrato real de Metadata.
- **Playback (pendiente como escenario independiente):** obtiene manifiesto HLS y descarga segmentos de video listo.
- **Upload (pendiente):** solo puede ejecutarse contra fixtures desechables y con limpieza/verificación de cuota posterior.

### Estado validado frente a objetivo

- **Especificado:** las diez decisiones de la tabla y los criterios anteriores.
- **Implementado:** CLI C++17; escenarios `login`/`read-only`; perfiles `smoke`/`fixed`/`capacity`; límites actuales 200/128; etapas 1–300 s; cooldown 0–300 s; umbrales estrictos; comparación pareada; JSON `capacity_stop`; métricas JSON/CSV p50/p95/p99 y throughput de éxitos. `catalog`, `playback`, `upload` y CPU/RAM siguen pendientes.
- **Fase 4:** Compose dual declara Users, Metadata y Streaming x2; `docker compose config -q` pasó. No se hizo `up`; la topología permanece provisional y no se permiten cargas write-capable sin persistencia/locking/fencing coordinados.
- **Fase 5 implementada:** job CI dedicado, opción `TECFLIX_COVERAGE` en `loadtest/CMakeLists.txt`, validación con `observability/scripts/check_coverage.py` y artefacto JSON. La sintaxis YAML pasó PyYAML local; la primera ejecución remota y el umbral alcanzado siguen pendientes. Las campañas de carga no se ejecutan en CI.
- **Fase 6:** existe procedimiento manual histórico; debe ampliarse a cuatro escenarios y recursos CPU/RAM. No se ejecutaron campañas nuevas ni se generaron resultados en este ciclo.
- **Pendiente/bloqueado:** cobertura branches ≥90%; upload/catálogo/playback como escenarios independientes; topología multi-host y almacenamiento/fencing; campañas single/dual, CPU/RAM y artefactos crudos.
- **Validado localmente el 2026-11-29:** `build/ci-loadtest` compiló y CTest pasó 6/6; el reporte LLVM midió líneas 97.00%, funciones 100.00%, regiones 96.50%, branches 89.49%. El gate de 90% falla por branches. Logs y JSON están en `build/diagnostic/` y `build/ci-loadtest/diagnostic-coverage.json`; no representan desempeño de APIs.

Las mediciones del harness no sustituyen una campaña real sobre ambas topologías. El primer error observado depende del entorno, datos, duración, rutas y perfil, y no representa un límite universal.

## Agent instructions

1. Antes de trabajar en load testing, leer esta especificación, su sección **Agent memory**, `../SPEC.md` y `SPEC_DASHBOARD.md`.
2. Tratar este archivo como la fuente de verdad del alcance de load testing. Si el código o un prompt entra en conflicto con una decisión documentada, señalar la discrepancia y actualizar la especificación de forma coherente.
3. No inventar endpoints, cargas, umbrales, credenciales, topologías ni resultados. Si faltan detalles no bloqueantes, dejar explícita la limitación; si la decisión cambia significativamente el comportamiento, pedir confirmación.
4. Mantener `Agent instructions` estable. Registrar en `Agent memory` las decisiones importantes en una línea breve, con motivo y estado cuando corresponda.
5. Cada vez que un prompt agregue o cambie requisitos, actualizar primero esta especificación y luego mantener sincronizada `GUIA_LOADTEST.md` con lo implementado y lo que siga pendiente.
6. Documentar la diferencia entre lo especificado, lo implementado y lo validado. No presentar una recomendación o plan como funcionalidad existente.
7. Para cambios de código, seguir las convenciones del repositorio, añadir pruebas enfocadas cuando corresponda y ejecutar la validación mínima relevante.

## Agent memory

- Decisión 1: se eligió el generador C++ `tecflix-loadtest` y se descartó k6 por mantener la pila C++, evitar dependencias externas y generar JSON propio. **Estado:** ejecutable, tests de componente y job CI/cobertura LLVM específicos implementados; primera ejecución remota pendiente.
- Decisión 2: se acordó Nginx en Docker, Compose single/dual y round-robin con healthchecks pasivos. **Estado:** topología parcial validada por el equipo; dual completa bloqueada por falta de estado coordinado en Users/Streaming.
- Decisión 3: se acordó balancear Users, Metadata y Streaming; la web queda fuera porque el requisito V2 se refiere a APIs. **Estado:** Compose declara dos procesos por API para login/read-only, pero la topología de un host con estado compartido sin coordinación sigue provisional y no equivale a HA física.
- Decisión 4: los límites actuales son 200 VUs read-only y 128 login; la rampa 1/8/32/64/128 ya está en config, pero no se ha ejecutado carga real.
- Decisión 5: se acordó degradación de capacity ante >1% de fallos o p95 >2000 ms, configurable por argumentos CLI. **Estado:** implementado y validado; el par termina antes de parar y JSON registra etapa, topología y criterio.
- Decisión 6: el alcance solicitado ahora incluye upload solo en entorno desechable; separar su coste de transcodificación del de playback. **Estado:** pendiente de implementación y validación segura.
- Decisión 7: se acordó compilar y probar loadtest en CI con cobertura LLVM mínima de 90%, sin generar carga real. **Estado:** job dedicado, opción CMake, verificación con `observability/scripts/check_coverage.py` y artefacto JSON implementados; primera ejecución remota pendiente.
- Decisión 8: smoke rechaza destinos externos incluso si están en `LOADTEST_ALLOWED_HOSTS`, para impedir tráfico remoto involuntario; fixed y capacity mantienen la allowlist para entornos autorizados. **Estado:** implementado en CLI con pruebas enfocadas; compilación y CTest de este cambio pendientes de validación local.
- Decisión 9: Users V2 usará PostgreSQL/Patroni como fuente compartida; el default V1 B-tree permanece. Streaming no tendrá carga de escritura balanceada hasta validar almacenamiento común y fencing. **Estado:** decisión de Users documentada; despliegue físico y Streaming pendientes.
- Decisión 10: entregar método reproducible y datos crudos para el paper, sin redactar su texto ni inventar resultados; limitar campañas a entornos locales autorizados y marcar como provisional toda comparación de la topología parcial. **Estado:** procedimiento documentado en Fase 6; corridas reales pendientes del equipo.
- Decisión 11: el load test soporta solo Linux y macOS; Windows está fuera de alcance. **Estado:** acordado; propuesta de job Linux para compilación/CTest pendiente de aprobación.
- Decisión 12: elevar la cobertura de ramas con tests de comportamiento, sin bajar el umbral ni excluir código. **Estado:** plan de tests aprobado; baseline Linux de 435/560 ramas y los 125 lados pendientes son datos reportados por el equipo, no regenerados en esta sesión; build, CTest y medición quedan pendientes de ejecución por el equipo.
- Fase 5: usar cobertura LLVM en un job CI dedicado, aplicar mínimo de 90% con `observability/scripts/check_coverage.py`, subir JSON como artefacto y no ejecutar carga real en pipelines. **Estado:** implementado; sintaxis YAML validada localmente, primera ejecución remota pendiente.
- C++17, rutas, perfiles actuales, formatos de reporte y sus diferencias con las decisiones aprobadas se detallan en las secciones 3 y 5. Todavía no hay resultados reales de campañas V2 ni métricas de cobertura que declarar.
- Fase 2: probar reportes, degradación de comparación y validación del CLI mediante casos aislados; extraer el parser con el cambio mínimo para inyectar argumentos/entorno y no depender de secretos ni servicios externos. **Estado:** cerrada en `810e62b`; después de Fase 3, los tests de umbral del contrato real también pasan.
- Fase 3: subir topes y reemplazar la parada ante cualquier fallo por umbrales configurables. **Estado:** implementada y validada el 2026-11-28; build completo, CTest 10/10 y gcov core 92.50%.
- Fase 4: Compose dual local declara dos procesos por API para login/read-only y pasa validación de sintaxis; no se levantó. La topología sigue provisional por Mongo standalone, mismo host/volúmenes y falta de coordinación de escrituras/fencing. Users V2 se selecciona documentalmente sobre PostgreSQL/Patroni, preservando el default V1 B-tree. Streaming físico sigue pendiente.
- Fase 6: documentar el protocolo y los datos requeridos para campañas locales reproducibles, sin ejecutar cargas ni redactar el paper. **Estado:** procedimiento documentado; resultados crudos pendientes de ejecución por el equipo.
- Decisión 13: escenarios requeridos login/catalog/playback/upload, rampa 1/8/32/64/128, p99, throughput de respuestas válidas y CPU/RAM asociados. **Estado:** especificado en este ciclo; implementación y campañas pendientes.
