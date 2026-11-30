# Tecflix — Aplicación web

Interfaz de Tecflix hecha con Vite, React 19 y TypeScript en modo estricto. Permite registrarse, iniciar sesión, ver la lista de videos (propios y públicos), reproducirlos con Shaka Player (HLS), subirlos con barra de progreso, editar su metadata, cambiarlos a público o privado y borrarlos. La subida se bloquea al alcanzar la cuota.

La web **no ordena ni pagina** los videos: se los pide así a la API de metadata. Los contratos que consume están en `SPEC.md`, y la explicación del código para la defensa en `Documentacion/Codigo_Web.md`.

## Requisitos

- Node.js 24 (probado con 24.22) y npm.
- La API de usuarios corriendo (por defecto en `http://localhost:8081`). Instrucciones en `Servicios/Servicio_Usuarios/` (rama `API_Usuarios`).
- Las APIs de metadata y streaming, o el modo simulado (ver abajo).

## Configuración

Copiar `.env.example` a `.env` y ajustar:

| Variable                 | Por defecto en el ejemplo | Para qué                                                   |
| ------------------------ | ------------------------- | ---------------------------------------------------------- |
| `VITE_USERS_API_URL`     | `http://localhost:8081`   | Registro, login, cuota                                     |
| `VITE_METADATA_API_URL`  | `http://localhost:8082`   | Lista, detalle y edición de videos                         |
| `VITE_STREAMING_API_URL` | `http://localhost:8083`   | Subida, estado de transcodificación, HLS, borrado          |
| `VITE_MOCK_VIDEO_APIS`   | `false`                   | `true` simula metadata y streaming (solo en `npm run dev`) |

Las tres URLs son obligatorias y deben ser `http` o `https`. Si falta alguna, la app no arranca y el error dice cuál. Cada API debe permitir CORS desde el origen de la web (`http://localhost:5173`), con las cabeceras `Authorization` y `Content-Type`.

### Modo simulado

Con `VITE_MOCK_VIDEO_APIS=true`, MSW intercepta en el navegador las peticiones a metadata y streaming. Así se puede recorrer la app sin esas APIs. La API de usuarios sigue siendo la real, porque el login y la cuota no se simulan. Los videos del catálogo simulado son del usuario con id 7, así que "Administrar" solo aparece en los que subas. En este modo no hay video real que reproducir. El simulador no entra en el build de producción.

## Comandos

```sh
npm install
npm run dev            # servidor de desarrollo en http://localhost:5173
npm test               # pruebas (Vitest + Testing Library + MSW)
npm run test:watch     # pruebas en modo observación
npm run coverage       # pruebas con informe en coverage/; falla si baja del 90 %
npm run lint           # ESLint sin advertencias permitidas
npm run format:check   # Prettier (npm run format corrige)
npm run build          # verifica tipos y genera dist/
npm run preview        # sirve dist/ para revisarlo
npm run e2e            # flujo de Playwright en Chromium (ver abajo)
```

## Prueba de punta a punta (Playwright)

Ocho pruebas funcionales en Chromium real, una por requisito del enunciado. La primera vez hay que descargar el navegador con `npx playwright install chromium`.

| Archivo                          | Pruebas                                                                                                          |
| -------------------------------- | ---------------------------------------------------------------------------------------------------------------- |
| `e2e/recorrido-completo.spec.ts` | Registro → login → subir → reproducir → editar → visibilidad → eliminar                                          |
| `e2e/autenticacion.spec.ts`      | Usuario repetido; contraseña incorrecta; páginas privadas sin sesión                                             |
| `e2e/catalogo.spec.ts`           | Orden por título, autor y fecha y paginación, hechos por la API de metadata                                      |
| `e2e/cuota.spec.ts`              | Con la cuota llena no se permite subir                                                                           |
| `e2e/privacidad.spec.ts`         | Un privado solo lo ve su dueño; uno público lo ve otro sin poder editarlo (solo con `E2E_MOCK_VIDEO_APIS=false`) |

Las funciones comunes están en `e2e/utilidades.ts`. Las pruebas corren de a una (`workers: 1`) porque con las APIs reales comparten el catálogo.

Playwright arranca la web con `vite dev`. La API de usuarios siempre es la real: si ya corre en `E2E_USERS_API_URL`, la reutiliza; si se da `E2E_USERS_SERVICE_COMMAND`, la arranca él mismo con una carpeta de datos temporal y secretos nuevos, sin tocar los datos de desarrollo. En Windows:

```sh
E2E_USERS_SERVICE_COMMAND='..\Servicios\Servicio_Usuarios\build\user-service.exe' npm run e2e
```

| Variable                                        | Por defecto             | Para qué                                           |
| ----------------------------------------------- | ----------------------- | -------------------------------------------------- |
| `E2E_USERS_SERVICE_COMMAND`                     | —                       | Comando que arranca la API de usuarios             |
| `E2E_USERS_API_URL`                             | `http://localhost:8081` | Dónde está (o se arranca) la API de usuarios       |
| `E2E_MOCK_VIDEO_APIS`                           | `true`                  | `false` usa metadata y streaming reales            |
| `E2E_METADATA_API_URL`, `E2E_STREAMING_API_URL` | `:8082`, `:8083`        | URLs reales de esas APIs                           |
| `E2E_VIDEO_FILE`                                | —                       | Video real a subir (necesario con las APIs reales) |

Con los simuladores, el último paso solo comprueba que se abre el reproductor, porque no hay HLS real. Con `E2E_MOCK_VIDEO_APIS=false`, además exige que el video cargue imagen sin errores. Si la API de usuarios es un build Debug, el registro y el login tardan varios segundos por el hash; Release es mucho más rápido.

## Rutas

| Ruta                  | Acceso          | Pantalla                                   |
| --------------------- | --------------- | ------------------------------------------ |
| `/`                   | —               | Redirige a `/login`                        |
| `/login`, `/register` | Solo sin sesión | Inicio de sesión y registro                |
| `/videos?page=&sort=` | Con sesión      | Lista paginada; el estado vive en la URL   |
| `/videos/:id`         | Con sesión      | Reproductor, metadata y acciones del dueño |
| `/upload`             | Con sesión      | Subida con cuota y progreso                |

## Estructura

```
src/
  api/          único lugar con HTTP: HttpClient, UsersApi, MetadataApi, StreamingApi, SessionStore
  features/     auth, videos, player, upload (pantallas, componentes y hooks de cada parte)
  components/   piezas compartidas (AppLayout, TextField)
  hooks/        useForm, useServices
  types/        tipos del dominio
  test/         servidor MSW, handlers y renderApp para las pruebas
```

La sesión se guarda en `sessionStorage`, así que se cierra al cerrar la pestaña. Un 401 en una petición con token cierra la sesión y lleva al login.

## Recuperación ante fallos parciales (V1)

- Si streaming acepta una subida pero falla la creación de metadata, la web guarda la operación de metadata pendiente para el usuario y reintenta crearla con el mismo `videoId`; **no vuelve a subir** automáticamente el archivo. La información pendiente se almacena en `localStorage` y puede persistir tras recargar.
- Si una eliminación queda incompleta, la web mantiene la operación pendiente y la reintenta cuando el servicio vuelve a estar disponible. Una respuesta `202 deletion_pending` de streaming **no significa** que la eliminación y la liberación de cuota hayan terminado; debe mantenerse pendiente hasta obtener una respuesta concluyente.
- Se han probado estos casos bloqueando solicitudes en las herramientas del navegador y restaurando la conexión. Las pruebas locales no sustituyen un E2E automatizado con tres APIs y MongoDB real.
- El estado de transcodificación se consulta a streaming; los datos descriptivos y la visibilidad provienen de metadata.

Los dos puntos que siguen sujetos a acuerdo del equipo son el orden de eliminación entre metadata y streaming y el soporte de `Idempotency-Key` para reintentar una subida cuya respuesta inicial se perdió. No deben considerarse implementados por el hecho de contar con operaciones de cuota idempotentes.

## Ejecutar el ZIP de Actions durante la defensa

Descarga el artefacto **tecflix-v2-web**, extráelo en una carpeta nueva y sirve su contenido con Python 3. El servidor incluido escucha en loopback y permite abrir directamente rutas como `/register` y `/videos`. Las rutas privadas requieren sesión.

```bash
unzip tecflix-v2-web.zip -d tecflix-web
cd tecflix-web
python3 serve.py --port 5173
```

Abre **http://localhost:5173**. El archivo público `config.json` contiene por defecto `{"profile":"direct"}`. Users, Metadata y Streaming usan el protocolo y nombre de host de la página con puertos 8081, 8082 y 8083. Para usar HAProxy cambia su contenido a `{"profile":"haproxy"}` y recarga la página. Los puertos pasan a 9281, 9282 y 9283.

Para hosts distintos, sustituye el objeto completo por tres URLs públicas, por ejemplo:

```json
{
  "VITE_USERS_API_URL": "http://localhost:8081",
  "VITE_METADATA_API_URL": "http://localhost:9282",
  "VITE_STREAMING_API_URL": "http://localhost:9283"
}
```

El archivo se descarga en cada arranque. Incluye únicamente destinos accesibles desde el navegador. Mantén credenciales y tokens fuera del archivo. Configura CORS en las APIs para el origen exacto de la página. Si la sirves por HTTPS, los endpoints también deben aceptar HTTPS. Para un servidor estático distinto, publica en la raíz del sitio y configura la navegación HTML de React hacia `/index.html`, preservando archivos estáticos y `/config.json`. En desarrollo, `npm run dev` continúa leyendo las variables `VITE_*` de la sección Configuración.
