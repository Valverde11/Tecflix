# Especificación Técnica del Proyecto: Tecflix (Spec-Driven Development)

## 1. Visión General
Tecflix es una aplicación web de streaming formada por una interfaz React/TypeScript y tres APIs C++: Users, Metadata y Streaming. V1 prioriza el flujo funcional y la persistencia definida para cada servicio. V2 añade alta disponibilidad, medición de rendimiento, calidad automatizada y paquetes reproducibles. La existencia de laboratorios o configuraciones no es prueba de disponibilidad física: cada objetivo conserva su estado y evidencia explícitos en `Documentacion/CIERRE_SPOF_V2_ESTADO.md`.

---

## 2. Stack Tecnológico General
- **Frontend:** React 19, TypeScript, Vite, Vitest y Shaka Player.
- **Backend:** APIs C++17; el modo PostgreSQL de Users usa C++20.
- **Persistencia:** Users V1 guarda datos binarios e índices B-tree en disco; Metadata usa MongoDB en integración real y ofrece repositorio en memoria para pruebas; Streaming persiste registros y medios en filesystem.
- **Video:** FFmpeg genera manifiestos y segmentos HLS.
- **Observabilidad:** OpenTelemetry exporta métricas HTTP y trazas vía OTLP hacia el Collector; las métricas van a Prometheus, las trazas a Tempo, y Grafana muestra ambas.
- **Pruebas:** CTest/GoogleTest, Vitest y Playwright en GitHub Actions.
- **Load testing:** ejecutable C++17 `tecflix-loadtest`; las campañas reales son manuales y requieren destinos autorizados.

---

## 3. Arquitectura del Sistema y Componentes

### 3.1. Aplicación Web (React + TypeScript)
- **Ruta/Ubicación:** `Aplicacion_Web/`
- **Requerimientos Funcionales:**
  - **Autenticación y Registro:** formularios de login y registro integrados con Users.
  - **Catálogo y Paginación:** listado de videos propios y públicos, ordenado y paginado mediante Metadata.
  - **Gestión de Videos:** subida, modificación de metadata, eliminación y visibilidad público/privado.
  - **Cuotas de Almacenamiento:** respetar el límite de cuota y bloquear una subida que lo exceda.
  - **Reproductor:** integración de Shaka Player para HLS.

### 3.2. API de Usuarios (C++)
- **Ruta/Ubicación:** `Servicios/Servicio_Usuarios/`
- **Interfaz:** REST API C++ con cpp-httplib.
- **Requerimientos Funcionales:**
  - Gestión de usuarios: registro, consulta, actualización y eliminación.
  - Persistencia V1: archivo binario personalizado y árboles B en disco.
  - Users ofrece una opción de repositorio PostgreSQL para el laboratorio V2. No se debe cambiar silenciosamente la fuente de verdad ni eliminar el requisito V1 del árbol B; cada despliegue declara su configuración.

### 3.3. API de Metadata (C++)
- **Ruta/Ubicación:** `tecflix-metadata/services/metadata-service/`
- **Interfaz:** REST API C++ con cpp-httplib.
- **Requerimientos Funcionales:**
  - Gestión de autor, duración, fecha, título, etiquetas y visibilidad de videos.
  - Integración con MongoDB mediante `mongocxx`; el modo memoria permite pruebas sin driver ni servidor MongoDB.
  - Listado con ordenación y paginación.

### 3.4. API de Streaming (C++)
- **Ruta/Ubicación:** `include/tecflix/` y `src/` en la raíz del repositorio.
- **Interfaz:** REST API C++ con cpp-httplib.
- **Requerimientos Funcionales:**
  - Transcodificación de videos en segundo plano mediante FFmpeg a HLS.
  - Los registros y archivos de medios son locales al proceso/despliegue actual. Locks de proceso no prueban exclusión entre hosts; la promoción remota requiere almacenamiento compartido o replicado, coordinación y fencing verificados.

### 3.5. Dashboard y Observabilidad
- **Instrumentación:** `observability/telemetry/` exporta métricas HTTP y un span de servidor por petición en las tres APIs.
- **Métricas y salud:** Prometheus/Grafana consultan métricas OTLP y sondas HTTP independientes. CPU y memoria de cada API salen de la telemetría (`process.cpu.time`, `process.memory.usage`) y se ven por instancia en el dashboard; `tecflix-loadtest` no las mide, así que se reportan con capturas de la misma ventana.
- **Trazas:** cada petición abre un span con la ruta normalizada y el código HTTP; si llega un encabezado W3C `traceparent`, el span continúa esa traza. Streaming reenvía su `traceparent` al consultar a metadata, así que la verificación de visibilidad aparece como hija en la misma traza. El Collector las envía a Tempo (`observability/stack/tempo.yaml`) y el dashboard tiene paneles de trazas con error y trazas lentas. `TECFLIX_TRACE_SAMPLE_RATIO` (0-1, por defecto 1) limita las trazas nuevas que se guardan.

---

## 4. Requerimientos de Arquitectura V2.0 (Alta Disponibilidad y Calidad)

### 4.1. Eliminación de Single Point of Failure (SPOF)
- Objetivo: dos instancias por API en máquinas físicamente independientes y balanceo delante de ellas.
- Users: el failover de API entre macOS y una VM Ubuntu está documentado, pero ambos equipos comparten dominio físico. La idempotencia de cuota usa `operationId` en el backend PostgreSQL del laboratorio.
- Metadata: hay laboratorio de replica set y escrituras con mayoría; falta demostrar dominios físicos independientes.
- Streaming: la recuperación dentro de Ubuntu está probada; el relevo entre máquinas queda bloqueado hasta validar almacenamiento común/replicado, exclusión bidireccional y fencing.
- Dos proxies sin endpoint estable independiente no eliminan el SPOF de entrada.
- Estados y evidencia: `Documentacion/CIERRE_SPOF_V2_ESTADO.md` y `Documentacion/MATRIZ_SPOF_FISICOS.md`. No elevar estados por inferencia.

### 4.2. Optimización de Performance
- Identificar y medir cinco oportunidades distintas sustentadas por métricas comparables de V1 antes de afirmar mejoras. Las mediciones existentes de índices Mongo están descritas en `Documentacion/RENDIMIENTO_5_MEJORAS.md`; deben comprobarse contra el dashboard V1 y no atribuir causalidad sin control experimental.

### 4.3. Pruebas de Carga y Estrés
- Comparar una y dos instancias con igual código, datos y carga. Escenarios: login, catálogo paginado, reproducción HLS y subida con cuota. Registrar p50/p95/p99, throughput de respuestas correctas, errores y CPU/RAM cuando haya una fuente observada.
- Usar una rampa reproducible (1, 8, 32, 64, 128, ...) hasta degradación/rechazo, sin superar límites seguros ni ejecutar carga real en CI. Guardar JSON/CSV en `performance/results/`, excluido de Git.
- Si una topología no tiene dos instancias seguras por API, etiquetarla provisionalmente y no presentarla como cumplimiento V2.

### 4.4. CI/CD y Pruebas
- **GitHub Workflows:** compilar, probar y publicar artefactos descargables identificados por sistema y arquitectura.
- **Cobertura:** mínimo 90% de líneas por Users, Metadata, Streaming y Web; el gate falla por debajo del umbral. Reportar aparte líneas, funciones, regiones y branches cuando se midan.
- **Pruebas funcionales:** Playwright en CI para registro, login, subida/transcodificación, orden/paginación, reproducción, edición, visibilidad, eliminación y cuota alcanzada.
- **Linux ARM64:** incluir o documentar e instalar dependencias runtime de Mongo (`libmongoc`, `libbson`, `libutf8proc`) y validar el paquete en ARM64.

---

## 5. Criterios de Aceptación
1. El código C++ mantiene límites claros, propiedad segura de recursos y nombres descriptivos; no añadir abstracciones sin necesidad.
2. Los componentes del frontend deben estar fuertemente tipados con Interfaces de TypeScript sin usar `any`.
3. Todos los endpoints REST deben cumplir con respuestas en formato JSON estandarizado y códigos de estado HTTP apropiados.
4. No marcar fases como completas sin comandos y evidencia verificables. Si faltan hardware o permisos, registrar `PENDIENTE DE EJECUTAR POR EL EQUIPO`.
5. No versionar secretos, videos, datos de prueba, resultados grandes ni artefactos de build. No redactar el paper académico con IA.
# Agent instructions
1. Usa desarrollo guiado por especificación: este archivo en la raíz es la fuente de verdad; registra incertidumbres y discrepancias en `Agent memory`.
2. Lee `Agent memory` antes de cambios de arquitectura. Mantén estables estas instrucciones y registra decisiones relevantes en una línea.
3. Antes de trabajar en load testing, lee `Documentacion/SPEC_LOADTEST.md` y `Documentacion/GUIA_LOADTEST.md`; antes de observabilidad, lee `Documentacion/SPEC_DASHBOARD.md`.


# Agent memory
- El API usa HLS (manifiesto M3U8 y segmentos MPEG-TS); es el formato de salida elegido para entregar video por bloques.
- La subida usa `application/octet-stream`, reserva cuota y se transcodifica con FFmpeg a HLS; registros y medios son persistencia local en el servicio actual.
- `TECFLIX_FFMPEG` permite indicar la ruta de FFmpeg cuando no está disponible en el `PATH`.
- El código del API se divide entre `include/tecflix`, `src` y `CMakeLists.txt`; los artefactos locales de build y video se excluyen del control de versiones.
- Se utiliza la cabecera cpp-httplib 0.62.0 ya instalada en `third_party/cpp-httplib`, sin descargar una segunda versión durante el build.
- V2 comprueba un primario MongoDB en `/ready` y prueba escrituras de mayoría con tres miembros para distinguir una elección de la pérdida de quórum.
- V2 tiene laboratorio PostgreSQL/Patroni-etcd y cliente multi-destino; esto no equivale por sí solo a resiliencia física.
- Streaming tiene recuperación y lock exclusivo en laboratorio POSIX; el almacenamiento compartido entre máquinas y fencing siguen pendientes de validación positiva.
- El paquete Linux ARM64 usa Release con drivers fijados. Los índices de catálogo se prueban sobre datos temporales y su despliegue es explícito.
- El relevo remoto de streaming requiere verificar un volumen compartido y excluir al escritor anterior antes de activar el respaldo en HAProxy.
