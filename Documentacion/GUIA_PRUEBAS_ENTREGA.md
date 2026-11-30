# Guía de pruebas para la entrega (V2)

Lista de verificación para quien hace las pruebas en máquinas reales antes de entregar.
El código, el CI y las pruebas automáticas ya están listos: aquí solo se **ejecuta, se
observa y se guarda evidencia**. El detalle de cada comando de infraestructura está en
las guías enlazadas; esta lista dice **en qué orden** y **qué hay que obtener**.

| Parte | Rubro del PDF | Resultado que hay que guardar |
|---|---|---|
| 1. Recorrido integrado | Todos (si "nada sirve en conjunto", la nota es 0) | Capturas del flujo y de Grafana |
| 2. Failover en dos máquinas | Eliminar SPOF (20 pts) | Tabla de cortes con tiempos de recuperación |
| 3. Load test single vs dual | Load-test (15 pts) | JSON/CSV del harness + capturas de CPU/memoria |
| 4. Subir la evidencia | — | PR con `performance/results/` y las notas |

Reglas para toda la sesión:

- Nunca escribir secretos (`AUTH_SECRET`, `SERVICE_SECRET`, contraseñas, tokens) en archivos
  versionados ni en capturas. Exportarlos solo en la terminal.
- Anotar en UTC el inicio y fin de cada prueba: sirve para ubicarla en Grafana.
- No editar a mano los JSON/CSV que genera el harness.

---

## 0. Preparación

1. **Descargar los ejecutables** del último CI verde de `V2test`: GitHub → Actions →
   *Tecflix V2 CI* → la corrida del commit más reciente → *Artifacts*.

   | Máquina | Artefacto |
   |---|---|
   | Mac (Apple Silicon) | `tecflix-v2-macos` |
   | Linux x86_64 (PC, WSL, VM Intel/AMD) | `tecflix-v2-linux-x86_64` |
   | Linux ARM64 (VM en Mac, Raspberry) | `tecflix-v2-linux-aarch64` |
   | Cualquiera (web ya compilada) | `tecflix-v2-web` |

   Cada paquete trae `user-service`, `metadata-service`, `tecflix-api` (streaming) y
   `tecflix-loadtest`. Verificación y dependencias de Linux:
   [README_BINARIOS_LINUX.md](README_BINARIOS_LINUX.md). Comprobar siempre
   `sha256sum -c SHA256SUMS` (o `shasum -a 256 -c` en macOS) y `uname -m` antes de usar.

2. **Anotar el commit** que se prueba (`git rev-parse HEAD`) y las IPs privadas de las dos
   máquinas (A y B). Las dos deben verse entre sí: `ping` y `curl` de A a B y de B a A.

3. **Levantar observabilidad** en una máquina (idealmente la que no se va a apagar):

   ```bash
   docker compose -p tecflix-observability -f observability/stack/docker-compose.yml up -d
   ```

   Grafana: `http://<ip>:3000` (admin/admin la primera vez; cambiarla). Dashboard
   *Tecflix - System Overview*. Cada API debe arrancar con su identidad para que se
   distingan en los paneles:

   ```bash
   export OTEL_SERVICE_NAME=user-service          # o metadata-service / streaming-service
   export SERVICE_INSTANCE_ID=maquina-a           # maquina-b en la otra
   export OTEL_EXPORTER_OTLP_ENDPOINT=http://<ip-observabilidad>:4318
   ```

   Si las APIs corren en otra máquina que el Collector, levantar el stack con
   `TECFLIX_OBSERVABILITY_BIND=<ip-privada>` para que el puerto 4318 acepte conexiones de
   la red (por defecto solo escucha en `127.0.0.1`). Con dos Collectors, cada API puede
   enviar también al otro con `TECFLIX_OTLP_SECONDARY_ENDPOINT`.

---

## 1. Recorrido integrado (una máquina, todo junto)

Objetivo: demostrar que web, usuarios, metadata y streaming funcionan **juntos**.

1. Arrancar las tres APIs y la web con la configuración de
   [TECFLIX_COMANDOS_Y_PRUEBAS.md](TECFLIX_COMANDOS_Y_PRUEBAS.md) §1–§5. Para que la web
   use las APIs reales: `VITE_MOCK_VIDEO_APIS=false`.
2. Recorrer en el navegador y marcar cada punto:

   - [ ] Registrar un usuario A y entrar.
   - [ ] Subir un video corto; esperar "listo" y **reproducirlo** (Shaka).
   - [ ] Catálogo: ordenar por título, autor y fecha; pasar de página.
   - [ ] Editar título y descripción.
   - [ ] Marcar el video como **privado**; registrar un usuario B y comprobar que B **no** lo
     ve ni lo puede reproducir. Volverlo **público** y comprobar que B sí.
   - [ ] Borrar el video y ver que el medidor de cuota baja.
   - [ ] Cuota: con un archivo que no quepa (o una cuenta llena), la subida se bloquea.

3. En Grafana, durante el recorrido, capturar: solicitudes por instancia, latencia p95,
   errores 5xx, salud de servicios, **CPU y memoria por instancia** y una traza de
   **Trazas lentas** abierta (debe verse `streaming-service` con `metadata-service` como hijo).

Guardar las capturas en `performance/results/entrega/recorrido/`.

---

## 2. Failover en dos máquinas (SPOF)

Topología: las tres APIs corren en **A y en B**; la web y el load test entran por HAProxy
(puertos 9281 usuarios, 9282 metadata y 9283 streaming), que reparte entre las dos.

- Arranque de cada nodo, túnel a MongoDB y HAProxy:
  [GUIA_OPERATIVA_TECFLIX_V2_HA.md](GUIA_OPERATIVA_TECFLIX_V2_HA.md) §2–§3. HAProxy:
  `observability/failover-lab/v2-multimaquina/` con las IPs reales en un archivo `.env`
  privado basado en `segundo-proxy.env.example`.
- Usuarios en los dos nodos **debe** usar `TECFLIX_USER_STORAGE=postgres` con la misma base;
  en modo `file` cada nodo tendría usuarios distintos (guía operativa §6).
- Streaming con cuotas y metadata: `TECFLIX_ENABLE_QUOTAS=1`,
  `TECFLIX_ENABLE_METADATA_AUTH=1` y `TECFLIX_STREAMING_EXCLUSIVE_STORAGE=1` (ver la
  cabecera de `src/main.cpp`).
- La web con `VITE_USERS_API_URL`, `VITE_METADATA_API_URL` y `VITE_STREAMING_API_URL`
  apuntando a HAProxy.

Para cada fila: anotar la hora UTC del corte, hacer la acción y medir cuánto tarda en
volver a funcionar el paso de comprobación (RTO). Con HAProxy revisando cada 1 s y 2 fallos
seguidos, lo esperable son unos pocos segundos.

| # | Corte | Comprobación mientras A está caído | Resultado esperado |
|---|---|---|---|
| 1 | Detener `user-service` en A | Login y ver cuota por HAProxy | Funciona vía B |
| 2 | Detener `metadata-service` en A | Catálogo, editar un video | Funciona vía B |
| 3 | Detener `tecflix-api` en A | Reproducir un video existente | Funciona vía B (ver límite abajo) |
| 4 | **Apagar la máquina A** (o desconectar su red) | Login, catálogo y reproducir | Todo sigue por B |
| 5 | Encender A y esperar | Panel de salud y estadísticas de HAProxy (`:9299`) | A vuelve a recibir tráfico |
| 6 | Repetir 1–5 cortando **B** | Igual | Todo sigue por A |

Plantilla (copiarla a `performance/results/entrega/failover.md`):

| Corte | Inicio UTC | Primer éxito UTC | RTO (s) | ¿Se perdió algún dato confirmado? | Observaciones |
|---|---|---|---:|---|---|
|  |  |  |  |  |  |

**Límites que hay que reportar con honestidad** (están en
[CIERRE_SPOF_V2_ESTADO.md](CIERRE_SPOF_V2_ESTADO.md) y
[MATRIZ_SPOF_FISICOS.md](MATRIZ_SPOF_FISICOS.md)):

- Si MongoDB o PostgreSQL corren en una sola máquina, apagar esa máquina tumba ese motor:
  anotarlo como SPOF que queda, no como fallo de la prueba.
- Streaming necesita que los dos nodos vean los mismos videos (almacenamiento compartido);
  sin eso, la fila 3 solo funciona con videos que estén en B.
- Si A y B son una Mac y una VM dentro de esa Mac, comparten energía: la fila 4 debe
  hacerse con dos equipos físicos para contar como "dos máquinas separadas".

---

## 3. Load test single contra dual

Objetivo del PDF: encontrar **en qué punto se degrada** el sistema y **en qué punto empieza
a rechazar peticiones**, con **un** servidor y con **dos**, usando usuarios concurrentes, y
documentar cómo se encontraron.

- **single** = las APIs de la máquina A, directo: `http://<ip-A>:8081`, `:8082`, `:8083`.
- **dual** = la entrada por HAProxy con A y B: `http://<ip-proxy>:9281`, `:9282`, `:9283`.

Las IPs privadas (10.x, 172.16–31.x, 192.168.x) se aceptan sin configuración extra.

Preparación:

```bash
# Que las trazas no agreguen carga: así los números se comparan con las mediciones V2.
export TECFLIX_TRACE_SAMPLE_RATIO=0      # en las seis APIs, antes de arrancarlas

# Cuenta de prueba y un video "listo" que exista para ambos caminos (nunca en archivos).
export LOADTEST_USERNAME='...'
export LOADTEST_PASSWORD='...'
export LOADTEST_VIDEO_ID='<id de 32 caracteres hexadecimales>'
```

Corridas (las funciones `run_login`, `run_read_only` y `run_timed` están en
[GUIA_LOADTEST.md](GUIA_LOADTEST.md) §7.2; cambiar sus URLs por las de arriba y
`--output` por `performance/results/entrega/loadtest`):

```bash
run_timed login-smoke        run_login smoke 1 10 0
run_timed login-capacity     run_login capacity 128 30 15
run_timed read-only-smoke    run_read_only smoke 1 10 0
run_timed read-only-capacity run_read_only capacity 200 30 15
```

`capacity` sube por 1, 8, 32, 64, 128, 160 y 200 usuarios concurrentes, corre cada nivel
contra single y contra dual (alternando cuál va primero) y se detiene en el primer nivel
donde los fallos pasan de 1 % o el p95 de 2 s. Cada corrida deja una carpeta `run-<fecha>`
con `comparison.json` y `comparison.csv` (una fila por nivel de usuarios, columna `vus`):

- **Punto de degradación:** el primer nivel donde `single_p95_ms` / `dual_p95_ms` pasa de
  2000 o `single_failure_percent` / `dual_failure_percent` pasa de 1. En el JSON, ese nivel
  trae `degradation_criteria` con la métrica y el valor exactos.
- **Punto de rechazo:** el primer nivel con `single_rejected` o `dual_rejected` > 0
  (respuestas 429/503: el sistema empezó a rechazar peticiones).
- **Comparación:** a igual `vus`, `single_successful_requests_per_second` contra
  `dual_successful_requests_per_second`, y `p95_change_percent`.

Durante cada corrida capturar en Grafana **CPU por instancia** y **Memoria por instancia**:
explican *por qué* se degrada (por ejemplo, login satura CPU por PBKDF2). Guardarlas en
`performance/results/entrega/loadtest/grafana/`.

---

## 4. Subir la evidencia

```bash
git switch -c evidencia-entrega origin/V2test
git add performance/results/entrega Documentacion
git status          # revisar que no haya secretos ni videos
git commit -m "evidencia: recorrido, failover y load test de la entrega"
git push -u origin evidencia-entrega
```

Abrir un PR hacia `V2test`. Con eso queda todo lo necesario para el paper (que se escribe
sin IA) y para crear los tags `v1.0` y `v2.0`.

## Lista final

- [ ] Recorrido integrado completo, con capturas.
- [ ] Failover: filas 1–6 con RTO y límites anotados.
- [ ] Load test: smoke y capacity de login y read-only, con JSON/CSV y capturas de CPU/memoria.
- [ ] Puntos de degradación y de rechazo identificados para single y dual.
- [ ] PR con la evidencia en `V2test`.
