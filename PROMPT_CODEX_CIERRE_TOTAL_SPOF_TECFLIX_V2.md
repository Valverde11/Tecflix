# MISIÓN PARA CODEX LOCAL — CIERRE INTEGRAL DE TECFLIX V2 / SINGLE POINTS OF FAILURE

> **Modo de trabajo:** ejecuta esta misión en el Codex que tiene acceso al repositorio local macOS; usa terminal/SSH hacia Ubuntu cuando el usuario lo autorice. No asumas que una instancia de Codex en la nube ve la VM privada. **No redactes el paper académico.**

## OBJETIVO EJECUTIVO

Soy el responsable del requisito **«Eliminar Single Points of Failure (SPOF)»** de Tecflix V2 (CE2103, Tecnológico de Costa Rica). Necesito que **implementes, automatices y verifiques**, en un mismo ciclo de trabajo y con el mínimo de repeticiones inútiles, todo lo pendiente:

1. **Usuarios redundantes** macOS + Ubuntu: registro/login cruzado, cuotas PostgreSQL idempotentes, failover y recuperación.
2. **Streaming redundante** macOS + Ubuntu: datos coherentes, HLS reproducible, coordinación de escritores y recuperación de transcodificación, tanto durante caída como en retorno del backend.
3. **Eliminar dependencias únicas de infraestructura**: MongoDB, PostgreSQL, almacenamiento y HAProxy; diseñar/desplegar lo que permitan los recursos existentes, dejar claramente identificado lo que necesite un anfitrión físico adicional.
4. **Cinco mejoras de rendimiento verificadas** con métricas reales antes/después, bajo carga comparable y sin inflar resultados por solicitudes fallidas. Coordinar con la rama/código de load-test de otro integrante, pero **NO hacer merge completo** ni sustituir la rama SPOF con su módulo.
5. **Binarios Linux ARM64 descargables desde GitHub Actions** para usuarios, metadata y streaming, validados en Ubuntu ARM64; con dependencias documentadas.

**Actúa sobre archivos y ejecuta comandos/pruebas, no te limites a un informe.** Mantén el sistema funcional y entrega una bitácora verificable de lo hecho. Prioriza soluciones pequeñas y reproducibles sobre reconstrucciones amplias.

## 0. FUENTE DE VERDAD / AMBIENTES

- Repositorio local macOS: `/Users/juan_rcx/Programacion/Tecflix`.
- Rama: `V2_Single_Point_Failure`.
- macOS: Apple Silicon ARM64, usuario `juan_rcx`.
- VM Ubuntu ARM64: usuario `tecflix`, IP anteriormente `192.168.64.2`, repo `/home/tecflix/proyectos/Tecflix`, host/gateway anteriormente `192.168.64.1`. Confirma direcciones y espacio libre; la VM tenía unos 2,2 GB disponibles en una revisión previa.
- Drivers Mongo C++ instalados en Ubuntu bajo `~/.local/tecflix-mongo-cxx`.
- PostgreSQL y MongoDB han sido probados en laboratorios locales; las configuraciones actuales pueden haber cambiado.
- Puertos conocidos del laboratorio: usuarios `8081` (HAProxy `9281`); metadata `8082` (HAProxy `9282`); streaming `8083` (HAProxy `9283`); estadísticas HAProxy `9299`.
- Archivos relevantes: `observability/failover-lab/v2-multimaquina/{compose.yaml,haproxy.cfg}`, `infraestructure/postgres-v2/ha-lab/`, `scripts/tecflix_v2_postgres_ha_lab.sh`, `scripts/tecflix_v2_mongo_replica_lab.py`, `scripts/tecflix_v2_failover_check.py`, `scripts/tecflix_v2_functional_lab.py`, `.github/workflows/tecflix-v2-ci.yml`, `SPEC.md`, `Proyecto - Tecflix.md` si están disponibles.
- **La fuente de verdad es el repositorio actual, no un ZIP histórico ni esta lista.** Examina los archivos existentes antes de aplicar cambios. No sobrescribas los últimos arreglos de CI ni de cobertura.

### Evidencia YA APROBADA: no repetir sin motivo

- GitHub Actions V2 acaba de terminar **en verde**, según la última validación del usuario; el usuario corrigió previamente Homebrew MongoDB y el bootstrap de PostgreSQL HA. Confirma el último estado y conserva los jobs verdes.
- Cobertura local de líneas C++: **usuarios 91,76 % (276/276 CTest), metadata 92,98 % (86/86 CTest), streaming 92,01 % (5/5 CTest)**.
- Streaming se mide mediante unión de líneas LCOV con **perfiles por ejecutable separados** para evitar `hash-mismatch` de `nlohmann/json`. No restaures el recolector antiguo sin esa corrección; verifica que el CI verde incluya el método actual.
- Aplicación web: **310 pruebas Vitest**, cobertura de líneas **97,72 %**, Playwright flujo registro → login → subir → reproducir aprobado.
- Ya se verificó metadata en macOS y Ubuntu con MongoDB, `/ready`, HAProxy con dos backends, caída y reincorporación (p. ej. 8/8 Ubuntu cuando Mac metadata se detiene; 4/4 al recuperar).
- Laboratorio funcional comprobó cuotas, autenticación cruzada, persistencia HLS, exclusión de segundo escritor, recuperación de FFmpeg, y laboratorio Patroni-etcd pasó en CI según el usuario.
- **No equivale a disponibilidad física real:** Ubuntu corre como VM en el Mac; MongoDB/Patroni pueden tener nodos redundantes solo dentro de un único host.

## 1. REGLAS DE AUTONOMÍA, VELOCIDAD Y SEGURIDAD

- **Quiero ahorrar tiempo**: no repitas CTest, Playwright, cobertura ni laboratorios de metadata aprobados salvo que hayas cambiado código que puedan afectar, CI haya dejado de pasar o necesites una comprobación mínima de regresión.
- Haz primero un inventario compacto de procesos/puertos, `git status`, builds, red, versiones, almacenamiento, salud de servicios, ramas y tests ya disponibles. El preflight debe ser de solo lectura.
- **NO** ejecutes `git reset --hard`, `git clean -fd`, cambios irreversibles, eliminación de volúmenes persistentes, restauraciones destructivas, reseteo de bases, cambios de claves o apagado del Mac/VM sin autorización.
- **NO** hagas push ni merge ni cambies de rama sin autorización. Puedes editar, ejecutar, documentar y preparar commits/diffs revisables.
- No leas/imprimas secretos de `.env`; usa variables ya suministradas, enmascara credenciales en logs y nunca las subas a Git. No publiques puertos de datos en Internet.
- No toques servicios de otros integrantes. Para inyección de fallos, usa procesos/containers desechables identificados como propios de la prueba, no compartidos. No utilices `docker compose down -v` sobre entornos existentes compartidos.
- Antes de ejecutar acciones SSH que cambien servicios remotos, pide aprobación para esa categoría de acciones; después agrupa pruebas repetibles en scripts con `trap` y rollback.
- Si una tarea depende de una tercera máquina, cuenta en la nube, equipo físico independiente o acceso/secretos que no existen, **no inventes una solución**. Completa lo verificable, prepara IaC/configuración y emite un bloqueo específico para aprobación del usuario.
- Evita cambios cosméticos, refactors masivos, nuevas dependencias pesadas en la VM, generación de datos enormes y largas ejecuciones repetidas.
- No declares éxitos sin códigos de salida, respuestas y datos observables. Las pruebas deben fallar (`exit != 0`) ante inconsistencia o ausencia de recuperación.

## 2. PREPARACIÓN PARA SSH / AUTOMATIZACIÓN

Ejecuta en el Mac, solo como diagnóstico:

```bash
cd /Users/juan_rcx/Programacion/Tecflix
git status --short
git log -1 --oneline
ssh -o BatchMode=yes -o ConnectTimeout=5 tecflix@192.168.64.2 'hostname; uname -m; df -h /; git -C /home/tecflix/proyectos/Tecflix status --short'
```

Si SSH falla, diagnostica causa (servicio SSH, red local, autenticación con clave), pero no copies claves privadas ni instales/habilites accesos sin aprobación. Si SSH funciona, automatiza comandos remotos y recuperación de logs con scripts ejecutables **desde macOS**. Verifica que Ubuntu tenga un commit correspondiente; no copies binarios macOS ni `build/` entre arquitecturas/OS. Si hay cambios locales en Ubuntu, respáldalos y concílialos sin descartarlos. Respeta compatibilidad libpqxx 7/8 en `postgres_user_repository.cpp`.

## 3. FASE A — ENTREGA RÁPIDA: LINUX ARM64 EN CI

**Se puede trabajar en paralelo a la configuración multi-API si no crea conflictos de archivos.**

1. Inspecciona el workflow verde actual. Añade un job **nativo** `runs-on: ubuntu-24.04-arm` para C++ usuarios, metadata y streaming. Verifica disponibilidad de runner y dependencias para el tipo de repositorio/cuenta, y evita costos inesperados.
2. Compila con CMake **Release**, sin `-fprofile-instr-generate`, con soporte requerido PostgreSQL y MongoDB habilitado, y telemetría opcional correctamente configurada. Prioriza paquetes oficiales para Ubuntu ARM64; si falta mongocxx, compílalo o usa una dependencia fijada/versionada y con caché cuando sea viable.
3. Ejecuta una prueba de arranque/smoke **por binario** con dependencias disponibles o mocks controlados. No repitas las 276+86+5 pruebas de cobertura salvo que el código objetivo cambie.
4. Empaqueta `user-service`, `metadata-service`, `tecflix-api` (verifica nombres reales), `README`, versiones, SHA256, arquitectura `aarch64`, y dependencias dinámicas necesarias (`file`, `ldd`); usa `actions/upload-artifact@v4` o versión compatible comprobada en el repo.
5. Descarga/probar el paquete en la VM Ubuntu ARM64 (si hay SSH), confirma `file`, permisos de ejecución, bibliotecas, y que la API pueda arrancar/servir al menos `/health` o `/ready` según configuración real. No afirmar «ejecutable portable» si depende de bibliotecas no incluidas.
6. Conserva los jobs macOS/CI existentes en verde. Si el job ARM64 requiere cambios complejos en bibliotecas, deja una estrategia documentada y un test verificable del packaging.

## 4. FASE B — USUARIOS REDUNDANTES ENTRE MÁQUINAS

- Inspecciona la configuración de `users_backend` en HAProxy y los detalles de `USER_SERVICE_ENABLE_POSTGRES`, backend seleccionado por entorno, JWT, `/ready` y cuotas.
- Prepara dos servidores en **macOS:8081** y **Ubuntu:8081** con la misma fuente consistente de usuarios y cuotas. **No** usar dos archivos locales divergentes; el respaldo debe consultar una base PostgreSQL accesible y consistente.
- Si PostgreSQL real sigue en Mac, úsalo inicialmente **solo para demostrar failover de API**, etiquetando correctamente ese SPOF de datos. No confundir este paso con resistencia a caída del Mac.
- Construye/lanzar usando scripts idempotentes para ambos equipos, sin sobreescribir instancias de desarrollo. Ajusta /ready para comprobar la dependencia de escritura si es necesario.
- Corre una **única secuencia de aceptación** con fixture temporal: crear usuario en nodo A, autenticar en B, registrar operación de cuota con `operationId`, hacer petición duplicada al otro nodo y comprobar una sola contabilización. Luego detener **solo** A, comprobar que HAProxy enruta todas las peticiones válidas a B y que login/lectura/cuota funciona; reiniciar A, comprobar reincorporación y estado consistente. Repetir caída de B solamente si aporta evidencia asimétrica; evitar una batería redundante.
- Registra respuestas HTTP, backend `X-Tecflix-Backend`, IDs anonimizados, contadores de cuotas, tiempo medido de recuperación y pérdida de peticiones. Si falla, encuentra la causa e implementa el arreglo mínimo.
- Preserva transacciones e idempotencia con PostgreSQL. Verifica la recuperación en sentido inverso si es operacionalmente necesario.

## 5. FASE C — STREAMING REDUNDANTE Y DATOS COHERENTES

- Inspecciona `VideoService`, `FfmpegTranscoder`, `UploadRecordStore`, directorios de uploads/HLS, locks/leases, cuota, tokens, descarga y rutas HTTP.
- No agregues `server ubuntu ...` a `streaming_backend` sin resolver antes **estado compartido**. El streaming actual solo incluye backend macOS y `/health`; valida si `/ready` debe comprobar acceso real al almacenamiento y dependencias.
- Diseña la solución más simple que preserve coherencia: almacenamiento compartido/replicado o almacenamiento de objetos accesible desde ambos nodos, con persistencia explícita de estado; si NFS reside en macOS, **rotula NFS como SPOF temporal**, no como solución física definitiva.
- Evita condiciones de carrera y transcodificación duplicada mediante bloqueo/lease persistente con expiración segura/fencing; no basarse solo en un lock de proceso local.
- Automatiza una sola secuencia integral: subida pequeña de video fixture y reproducción HLS en nodo A; acceso a los mismos segmentos desde B; caída controlada de A durante reproducción o transcodificación; B sirve contenidos persistidos, recupera o reprograma trabajo interrumpido sin corrupción y sin cobrar cuota doble; recuperación de A sin escritores simultáneos. Recoge evidencia HTTP/HLS/FFmpeg y logs.
- Habilita streaming en ambos backends HAProxy **solo después** de que esos criterios pasen. Documenta qué se conserva ante pérdida de proceso, de VM, de almacenamiento y de host.

## 6. FASE D — SPOF DE INFRAESTRUCTURA: LA RESTRICCIÓN FÍSICA ES REAL

- Haz inventario de fallos: HAProxy único, MongoDB primario/quórum, PostgreSQL/Patroni/etcd, disco de vídeos, host físico del Mac, red, túnel SSH, DNS/endpoint público, monitor/observabilidad. Crea matriz `componente → dependencia única → caída simulada → continuidad → RTO/RPO medidos → estado`.
- Los laboratorios con tres contenedores en **un mismo Mac no eliminan el SPOF físico**. Ubuntu como VM del Mac tampoco cuenta como máquina físicamente independiente. No declares que el proyecto tolera perder el Mac.
- Para eliminar el SPOF físico necesitas **al menos otro anfitrión físico independiente**, y para sistemas con mayoría/quórum probablemente un **tercer dominio de fallo/voto testigo** con conectividad y distribución adecuadas. La distribución debe mantener quorum al perder un host; dos nodos lógicos no implican mayoría después de una pérdida. Define requisitos mínimos de hardware/cuenta, red, almacenamiento persistente y permisos.
- Si existe un segundo equipo físico de un compañero o VM remota, solicita los datos **no sensibles** de acceso mediante configuración aprobada; el usuario gestionará secretos y costos. Automatiza despliegue reproducible en los anfitriones autorizados. Si no existe, prepara topología final, archivos de ejemplo sin secretos, runbook y pruebas de proceso/VM como evidencia parcial.
- MongoDB: valida réplica, elecciones, writeConcern, confirmación durable y ausencia de split-brain tras pérdida de un dominio de fallo.
- PostgreSQL: Patroni/etcd distribuidos, promoción sincronizada, escrituras después del failover y fencing; no confundir `postgres-ha` verde en un runner único con replicación física distribuida.
- Almacenamiento HLS: elimina el servidor/disco único o deja claramente bloqueado el objetivo físico hasta contar con volumen/objeto redundante real.
- HAProxy: segundo balanceador en otro host **y un mecanismo de entrada con failover** (VIP apropiada a la red, DNS failover con limitaciones verificadas o un LB externo); dos HAProxy sin punto de entrada alterno no resuelven el SPOF.
- Las pruebas de «caída física» solo pueden afirmarse realizadas con infraestructura física independiente y monitor de cliente externo; no simules un apagado del Mac que también apaga Codex y la VM.

## 7. FASE E — CINCO MEJORAS DE RENDIMIENTO CON EVIDENCIA

- No importar/mergear toda la rama `Load-test` del compañero. Reutilizar, **sin modificar código del compañero**, un cliente de carga existente si aporta resultados correctos; o escribir un script mínimo dedicado a nuestras APIs.
- Escoge cinco mejoras pequeñas y justificadas en **código o configuración** (ejemplos a evaluar: índices Mongo/Postgres, paginación, reutilización de conexiones, keep-alive, caché coherente, optimización de comprobaciones readiness o uso eficiente de FFmpeg). **No consideres automáticamente estos ejemplos como mejoras demostradas**.
- Para cada una: baseline y después bajo **misma carga, datos, hardware, concurrencia, duración y estado de calentamiento**; preferible tres ejecuciones cortas por configuración si el tiempo lo permite. Reportar latencia p50/p95, solicitudes **exitosas**/s, porcentaje de errores, CPU/memoria si están disponibles. Si falla una solicitud, no contarla como throughput efectivo.
- Coordinar mediciones con el compañero responsable de performance: mantener alcance SPOF separado. Si no hay baseline confiable, generar uno en entorno seguro antes del cambio.
- Validar que ninguna optimización degrade coherencia o disponibilidad ante failover. No inventar ganancias ni afirmar mejoras con métricas no comparables.

## 8. PLAN DE PRUEBAS MÍNIMAS, SIN REPETICIONES

**Solo los siguientes gates son imprescindibles tras cada componente:**

1. `git diff --check` + build del objetivo cambiado + sus pruebas unitarias afectadas.
2. Smoketest por nuevo ejecutable ARM64 en Ubuntu.
3. Una secuencia end-to-end de usuarios A/B → caída → B solo → recuperación (incluye cuota idempotente).
4. Una secuencia end-to-end de streaming A/B → caída → HLS/recuperación → retorno (incluye escritores/cuota).
5. Prueba dirigida de failover/consistencia de la dependencia distribuida **solo si se desplegó realmente una topología nueva**.
6. Una comparación de rendimiento representativa por mejora con fallos y throughput exitoso.
7. Un GitHub Actions verde después de integrar cambios, y descarga/verificación de artefactos.

No ejecutar los laboratorios de metadata, Playwright completo, MongoDB local, CTest masivos y cobertura de nuevo **sin que haya cambiado algo relevante o CI esté rojo**. Sin embargo, **no suprimas las pruebas de failover, integridad y almacenamiento requeridas para afirmar SPOF resuelto**.

## 9. ENTREGABLES OBLIGATORIOS

Crea/actualiza como mínimo estos archivos en `Documentacion/` (elige nombres consistentes si ya existen):

- `CIERRE_SPOF_V2_ESTADO.md`: tabla de los cinco objetivos con `COMPLETO`, `PARCIAL`, `BLOQUEADO`, pruebas, rutas de logs y bloqueos externos.
- `EVIDENCIA_USUARIOS_Y_STREAMING_HA.md`: comandos, endpoints, capturas textuales anonimizadas, recuperación, consistencia, resultados `PASS/FAIL`, tiempos medidos.
- `MATRIZ_SPOF_FISICOS.md`: riesgos de fallos físicos, topología actual y final, dominios de fallo, dependencias y recursos externos requeridos.
- `RENDIMIENTO_5_MEJORAS.md` + CSV/JSON: antes/después reales, unidad y metodología.
- `README_BINARIOS_LINUX_ARM64.md`: runner, toolchain, artefactos, dependencias, comprobación `file/ldd`, modo de instalación y smoke tests.
- Scripts de arranque/parada/validación de laboratorio idempotentes, con salida no cero al fallar y logs resumidos; preservar servicios ajenos.

**Reporte final en tu respuesta:** qué cambiaste, comandos ejecutados, exit codes, estado real de los cinco objetivos, pruebas omitidas porque ya estaban aprobadas, nuevas pruebas efectivamente corridas, riesgos y **lista exacta de recursos/aprobaciones externas pendientes**. Incluye `git status --short`, `git diff --stat` y el número/URL de GitHub Actions solo si puedes verificarlo. Prepárame un diff revisable; NO hagas push sin permiso.

## 10. INSTRUCCIÓN DE ARRANQUE

Comienza inmediatamente con el preflight de solo lectura y continua con las fases A, B y C tanto como permitan los accesos. No solicites confirmaciones para leer, compilar o ejecutar pruebas locales no destructivas autorizadas. Para permisos de red, reinicio de servicios compartidos, acceso remoto con efectos o uso de infraestructura nueva, solicita una aprobación específica. Si aparece un bloqueo externo, **no detengas todo el trabajo**: trabaja en la siguiente fase independiente y documenta el bloqueo.

**No basta un informe: implementa la configuración, el código y los tests necesarios donde tengas acceso. La honestidad técnica es imprescindible: no etiquetes una prueba local como alta disponibilidad física.**
