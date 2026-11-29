# Especificación Técnica del Proyecto: Tecflix (Spec-Driven Development)

## 1. Visión General
Tecflix es un sistema distribuido de streaming de video diseñado para la plataforma web, compuesto por un frontend reactivo, múltiples servicios backend en C++ organizados en microservicios/APIs, almacenamiento estructurado y binario, observabilidad completa y mecanismos de alta disponibilidad[cite: 1, 2, 3].

---

## 2. Stack Tecnológico General
- **Frontend Web:** ReactJS 18+ con TypeScript.
- **Reproducción de Video:** Reproductor open-source (Shaka Player o Dash.js) compatible con protocolos MPEG-DASH / HLS[cite: 2].
- **Backend APIs:** C++ (C++17/C++20) para API de Usuarios, API de Metadata y API de Streaming[cite: 2].
- **Base de Datos y Almacenamiento:** 
  - Archivos binarios estructurados en disco con **Árbol B** indexado para el API de Usuarios[cite: 2].
  - **MongoDB** para el API de Metadata[cite: 2].
  - Sistema de archivos local / Red distribuida para bloques transcodificados de video[cite: 2].
- **Procesamiento de Video:** FFMPEG (transcodificación de formatos y fragmentación)[cite: 2].
- **Observabilidad:** OpenTelemetry (Traces y Métricas) integrado con Prometheus / Grafana / Aspire[cite: 3].
- **Pruebas y CI/CD:** GitHub Actions (Pipelines), pruebas unitarias C++ (GoogleTest / Catch2) y React (Vitest / Jest), Pruebas Funcionales E2E con Playwright[cite: 3].
- **Pruebas de Carga:** k6 / Locust / Apache JMeter[cite: 3].

---

## 3. Arquitectura del Sistema y Componentes

### 3.1. Aplicación Web (ReactJS + TypeScript)
- **Ruta/Ubicación:** `/frontend`
- **Requerimientos Funcionales:**
  - **Autenticación y Registro:** Formularios de Login y Registro integrados con el API de Usuarios[cite: 2].
  - **Catálogo y Paginación:** Visualización de videos propios y públicos ordenables por título, autor y fecha de carga[cite: 2]. La ordenación y paginación se realiza delegando la consulta al API de Metadata[cite: 2].
  - **Gestión de Videos:** Subida de videos, modificación de metadata, eliminación y alternancia de visibilidad (Público/Privado)[cite: 1, 2].
  - **Cuotas de Almacenamiento:** Control estricto del límite asignado por usuario. Bloquear la subida cuando la cuota sea superada[cite: 2].
  - **Reproductor:** Integración de Shaka Player / Dash.js para streaming adaptativo[cite: 2].

### 3.2. API de Usuarios (C++)
- **Ruta/Ubicación:** `/services/user-service`
- **Interfaz:** REST API en C++ (usando Crow, Pistache o HTTPLib)[cite: 2].
- **Requerimientos Funcionales:**
  - Gestión CRUD completa de usuarios (Registrar, Consultar, Actualizar, Eliminar)[cite: 2].
  - Persistence Engine: Guardado directo en **archivo binario** personalizado[cite: 2].
  - Indexación: Implementación nativa de un **Árbol B en disco** para optimización de búsquedas[cite: 2].

### 3.3. API de Metadata (C++)
- **Ruta/Ubicación:** `/services/metadata-service`
- **Interfaz:** REST API en C++[cite: 2].
- **Requerimientos Funcionales:**
  - Gestión de metadatos de videos: autor, duración, fecha de carga, título, tema, etiquetas y estado de visibilidad[cite: 1, 2].
  - Integración directa con MongoDB usando `mongocxx` driver[cite: 2].
  - Endpoints para listado con soporte de ordenación (título, autor, fecha) y paginación[cite: 2].

### 3.4. API de Streaming (C++)
- **Ruta/Ubicación:** `/services/streaming-service`
- **Interfaz:** REST API en C++[cite: 2].
- **Requerimientos Funcionales:**
  - Transcodificación de videos en background al momento de la carga mediante **FFMPEG** (conversión a segmentos HLS/DASH)[cite: 2].
  - Servicio de entrega de bloques/chunks de video hacia el reproductor web de manera eficiente[cite: 2].

### 3.5. Dashboard y Observabilidad
- **Instrumentación:** OpenTelemetry C++ SDK en las 3 APIs y OpenTelemetry JS en el Frontend[cite: 3].
- **Métricas:** Latencia de endpoints, tasa de errores (HTTP 5xx/4xx), uso de CPU/memoria y throughput de streaming[cite: 3].
- **Visualización:** Configuración de Prometheus + Grafana o Aspire para consumo e interpretación de métricas y traces[cite: 3].

---

## 4. Requerimientos de Arquitectura V2.0 (Alta Disponibilidad y Calidad)

### 4.1. Eliminación de Single Point of Failure (SPOF)
- Mapeo y ejecución en al menos 2 instancias independientes/separadas para cada API (Usuarios, Metadata, Streaming)[cite: 3].
- Implementación de balanceador de carga (Nginx / HAProxy / Traefik) frente a los servicios[cite: 3].

### 4.2. Optimización de Performance
- Identificación y resolución de al menos 5 cuellos de botella basados en las métricas de la V1.0 (ej. caching de metadata, hilos de FFMPEG, optimización de B-Tree)[cite: 3].

### 4.3. Pruebas de Carga y Estrés
- Scripts de carga simulando usuarios concurrentes para medir capacidad límite de 1 servidor vs. 2 servidores con balanceador[cite: 3].

### 4.4. CI/CD y Pruebas
- **GitHub Workflows:** Pipeline de compilación y empaquetado automático de ejecutables C++ y cliente React[cite: 3].
- **Cobertura:** Mínimo **90% de cobertura de código** mediante pruebas unitarias en todos los componentes[cite: 3].
- **Pruebas Funcionales:** Pruebas E2E automatizadas usando **Playwright** totalmente integradas en GitHub Actions[cite: 3].

---

## 5. Criterios de Aceptación para Agentes de IA
1. Todo código C++ debe estar estructurado bajo principios del paradigma orientado a objetos (OOP) y buenas prácticas de memoria[cite: 1, 5].
2. Los componentes del frontend deben estar fuertemente tipados con Interfaces de TypeScript sin usar `any`.
3. Todos los endpoints REST deben cumplir con respuestas en formato JSON estandarizado y códigos de estado HTTP apropiados.
4. El pipeline en GitHub Actions debe ejecutarse sin errores antes de consolidar ramas o crear tags para V1.0 y V2.0[cite: 3, 4].
# Agent instructions
1. Act as an expert in software engineering, modern C++ (C++17 or later), ReactJS with TypeScript, distributed systems and video streaming.
2. Use the model "[model name]".
3. Design and build "Tecflix", a video streaming system, using object-oriented programming in every component. Project for CE 2103 (Algorithms and Data Structures II, TEC, II Semester 2026).
4. Work with spec-driven development: this file is the source of truth. If something is unclear or contradictory, do not silently make it up: record your assumption in "Agent memory".
5. Use the SPEC.md file as memory to store the agent's decisions. For this, use the section called "Agent memory".
6. Before starting any task, read "Agent memory". Every time you make an important decision, add it there in one short line (what you decided and why). Do not modify the "Agent instructions" section.


# Agent memory
- El API usa HLS (manifiesto M3U8 y segmentos MPEG-TS); es el formato de salida elegido para entregar video por bloques.
- La subida es `application/octet-stream` y se transcodifica en segundo plano con FFmpeg; al no estar definidos autenticación ni base de datos, los trabajos se mantienen en memoria y los archivos en almacenamiento local.
- `TECFLIX_FFMPEG` permite indicar la ruta de FFmpeg cuando no está disponible en el `PATH`.
- El código del API se divide entre `include/tecflix`, `src` y `CMakeLists.txt`; los artefactos locales de build y video se excluyen del control de versiones.
- Se utiliza la cabecera cpp-httplib 0.62.0 ya instalada en `third_party/cpp-httplib`, sin descargar una segunda versión durante el build.
- V2 comprueba un primario MongoDB en `/ready` y prueba escrituras de mayoría con tres miembros para distinguir una elección de la pérdida de quórum.
- V2 prueba PostgreSQL síncrono con Patroni y etcd. Los clientes usan varios destinos de libpq y seleccionan una sesión de escritura.
- V2 permite un único escritor de streaming por carpeta en el laboratorio POSIX y comprueba el relevo con datos HLS persistidos.
- El paquete Linux ARM64 usa Release con drivers fijados. Los índices de catálogo se prueban sobre datos temporales y su despliegue es explícito.
- El relevo remoto de streaming requiere verificar un volumen compartido y excluir al escritor anterior antes de activar el respaldo en HAProxy.
