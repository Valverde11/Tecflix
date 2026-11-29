# Evidencia de usuarios y streaming

## NFSv4 aislado · preparación autorizada

El Mac montó el nuevo export privado `/videos` con NFS 4.0 y pasó la prueba individual de escritura, lectura y flock. El extremo del túnel en Ubuntu escucha en loopback. El montaje del segundo cliente requiere autenticación administrativa interactiva. El relevo sigue bloqueado hasta verificar el mismo recurso y exclusión en ambos sentidos. [Configuración, resultados y reversión](../observability/failover-lab/nfs-streaming/README.md).

## Almacenamiento de streaming · 29-11-2026 · `396c1cc`

El Mac comparte `build/v2-streaming-share` por VirtFS. La inspección SSH confirmó que Ubuntu monta 9p en `/mnt/tecflix-streaming-lab` y bindfs en `/mnt/tecflix-streaming-lab-rw`. Según la prueba comunicada por el operador, los dos sistemas intercambian archivos, pero Ubuntu consigue el lock exclusivo mientras macOS todavía lo mantiene. El control falla en BLOCKED. La ruta queda descartada para el relevo.

**Evaluación NFS.** En el Mac está disponible `/sbin/mount_nfs`; `nfsd status` indicó que el servicio no estaba ejecutándose. En Ubuntu no se encontró un montaje NFS, `mount.nfs` o Ganesha en el PATH y la sesión SSH no obtuvo acceso administrativo no interactivo. Tampoco había una imagen de servidor NFS entre las imágenes locales de Docker. No se montó ni verificó un export NFS en este ciclo.

**Siguiente ensayo.** Usar un servidor NFSv4 aislado y un volumen nuevo exclusivo del laboratorio. Restringir el acceso a los dos clientes por la interfaz privada y configurar permisos que permitan a ambos usar el fixture privado. Montar el mismo export como cliente en **ambos** sistemas, incluido el Mac. Mantener intactos el recurso 9p existente y la configuración de los servicios compartidos. Antes de iniciar APIs, ejecutar sobre los dos montajes:

```bash
python3 scripts/tecflix_v2_share_check.py tecflix@192.168.64.2 "$MONTAJE_NFS_MAC" "$MONTAJE_NFS_UBUNTU"
```

Se exige salida 0 y exclusión en ambos sentidos. El estado actual es **relevo bloqueado**. Una prueba positiva con ambos clientes conectados habilitaría el ensayo de caída de proceso; promover durante una partición requiere además revocar el acceso de escritura al nodo anterior y confirmar esa revocación. La pérdida del Mac sigue afectando a la VM y al almacenamiento hospedado en él.

## Aceptación con Ubuntu real en `6db0861`, 28-11-2026

El Mac ejecutó el cliente SSH en modo no interactivo con la clave de host comprobada. El nodo B se identificó como `tecflix-node-b`, Linux aarch64, Ubuntu 26.04.1 LTS, con 2,0 GiB libres al inicio. El repositorio y el paquete de Ubuntu indicaron el mismo commit. La verificación de todos los archivos de `SHA256SUMS` pasó. GitHub Actions completó los jobs `functional`, `postgres-ha` y `linux-arm64`. [Ejecución 7](https://github.com/Valverde11/Tecflix/actions/runs/46206071776)

### Usuarios entre macOS y Ubuntu — PASS, salida 0

El nodo A usó el ejecutable macOS y B el ELF del paquete extraído en la VM. Se utilizó un HAProxy desechable con cabecera de backend, una base PostgreSQL nueva en el Mac y un único reenvío SSH del socket Unix a una carpeta privada de Ubuntu. La inyección de fallo detuvo exclusivamente A. El resultado cubre pérdida de proceso con la base y el túnel disponibles.

| Operación | Resultado observado |
|---|---|
| Registro en A y login en B | HTTP 201 y 200. Se observó reparto inicial de 3 sondas por nodo. |
| Reserva y reintento entre nodos | A reservó 400 bytes. La misma operación enviada a B devolvió 400 bytes acumulados. |
| Caída de A | En la ventana estable, B respondió 6/6. Hubo una sonda fallida durante la transición. El login por HAProxy devolvió 200 a los 4,785 s de iniciar la parada, incluida la ventana de muestreo. El token emitido antes del fallo permitió leer el perfil. |
| Cuota durante el fallo y al volver A | El reintento por HAProxy mantuvo 400 bytes. A volvió al reparto (1 respuesta de A y 5 de B en la primera ventana de regreso, cero errores). Liberar la reserva por A dejó el contador en 0. |

```bash
export PATH="/opt/homebrew/opt/postgresql@17/bin:$PATH"
release=/home/tecflix/tecflix-v2-release/tecflix-v2-linux-aarch64
TECFLIX_DISPOSABLE_DATABASES=1 python3 scripts/tecflix_v2_repository_fixture.py postgres \
  python3 scripts/tecflix_v2_functional_lab.py --users build/coverage-v2/users/user-service \
  --users-only --docker-proxy --ubuntu 192.168.64.2 --ubuntu-users "$release/user-service"
```

Log local: `build/v2-6db0861-usuarios-remotos.log`.

### Recuperación de streaming dentro de Ubuntu — PASS, salida 0

El paquete ejecutó usuarios y streaming en la VM con un volumen temporal ext4 propio. La cuota usó PostgreSQL del fixture mediante el socket privado. El video era privado y se validó el token de su propietario con el modo de acceso por propietario de streaming. Esta prueba dirigida es independiente de la API de metadata.

1. Se subió un video de 16 s y 211 196 bytes. El cliente recibió HTTP 202. El verificador comprobó en `/proc` que el hijo ya era FFmpeg real y tenía abierto el original. Pausó ese hijo mediante pidfd y mató exclusivamente su API.
2. El intento de iniciar otro escritor terminó con código 1 y el diagnóstico de bloqueo exclusivo. Se terminó el FFmpeg huérfano del fixture por pidfd y se confirmó su muerte antes del relevo.
3. El siguiente proceso recuperó el registro de subida. A los **0,529 s** de la caída se habían descargado el manifiesto completo y sus dos segmentos. FFmpeg decodificó los **320 cuadros** por la playlist descargada, con comprobación estricta de errores.
4. Tras detener el respaldo y arrancar de nuevo el escritor original, el manifiesto y ambos segmentos coincidieron byte a byte. La cuota leída antes y después del retorno fue **211 196 bytes**.

| Archivo servido | Bytes | SHA256 |
|---|---:|---|
| index.m3u8 | — | `7bf27129d78471d0f1008ce21e9eb4802bbf47cedcf9b5de8acb3b3cfb63d8e8` |
| segment_00000.ts | 182 924 | `841299fc35f2f314ed7a3b38ee806a1136479eadde21ea3f90963c9684617e24` |
| segment_00001.ts | 52 076 | `aac83339e2b4a2a8fbbe317b92daf4dc497246627265a28a9faee242fedac3b5` |

```bash
python3 scripts/tecflix_v2_repository_fixture.py postgres \
  python3 scripts/tecflix_v2_ubuntu_streaming.py tecflix@192.168.64.2 "$release" /home/tecflix/proyectos/Tecflix
```

Log local: `build/v2-6db0861-streaming-ubuntu.log`.

### Volumen entre sistemas — relevo bloqueado

En Ubuntu, `findmnt` mostró ext4 y la partición EFI; no se encontró un montaje virtiofs, 9p, NFS, CIFS o SSHFS, ni una etiqueta compartida anunciada por virtio. En el Mac tampoco se identificó un montaje remoto para videos. El control negativo Mac `/private/tmp` ↔ Ubuntu `/tmp` salió con **código 1**: B no vio el marcador aleatorio. Log: `build/v2-6db0861-share-negative.log`.

Con las dos rutas privadas autorizadas, ejecutar primero `python3 scripts/tecflix_v2_share_check.py tecflix@192.168.64.2 RUTA_MAC RUTA_UBUNTU`. El protocolo exige lectura y escritura recíprocas en el mismo archivo y contención real de flock mientras cada nodo conserva el descriptor. La ruta Mac puede ser la carpeta de origen exportada por el hipervisor. Los permisos deben permitir a ambos usuarios trabajar dentro del fixture privado.

En el Mac se preparó el directorio vacío `build/v2-streaming-share`. Para usarlo con UTM hace falta autorizar compartir únicamente ese directorio en lectura/escritura y montar el recurso en Ubuntu, por ejemplo en `/mnt/tecflix-streaming-lab`. El montaje depende del dispositivo que UTM presente al invitado y de sus permisos de administración. Si es necesario apagar la VM para añadir el dispositivo, hace falta aprobación específica. Tras el montaje, el comando de comprobación desde la raíz del checkout es:

```bash
python3 scripts/tecflix_v2_share_check.py tecflix@192.168.64.2 \
  "$PWD/build/v2-streaming-share" /mnt/tecflix-streaming-lab
```

El laboratorio completo ejecuta esta verificación antes de iniciar las APIs. Para devolver el control a A, el supervisor de B debe confirmar que terminó el proceso, que el volumen conserva el marcador y que pudo adquirir el lock del escritor, incluso si sobrevive un encoder. Una pérdida de confirmación cancela la promoción y conserva el fixture compartido para inspección. Las cinco pruebas dirigidas del protocolo pasaron en el Mac. Falta comprobarlo sobre el volumen real y, para promoción durante partición, cercar al nodo anterior desde un mecanismo independiente que le revoque el acceso a escritura. Se conserva el único destino actual de HAProxy para streaming.

## Inventario histórico de solo lectura en 55e4d27

El checkout estaba en `55e4d27`, rama `V2_Single_Point_Failure`, con índice vacío y el archivo de misión sin seguimiento. macOS ARM64, Docker cliente/motor 29.9.3, 6,3 GiB disponibles al inicio. El proxy V2 y PostgreSQL aparecieron activos. La consulta siguiente devolvió `tecflix_v2 | users | quota_operations | apply_quota_operation(bigint,text,bigint) | off`.

```sql
SELECT current_database(), to_regclass('users'), to_regclass('quota_operations'),
       to_regprocedure('apply_quota_operation(bigint,text,bigint)'),
       current_setting('transaction_read_only');
```

| Sonda | Mac / Ubuntu directos | HAProxy |
|---|---|---|
| Usuarios `/ready` | Ambos rechazaron TCP en 8081 | 9281 respondió 503, ambos DOWN |
| Metadata `/ready` | Ambos 200 en 8082 | 9282 respondió 200 con cabecera ubuntu, ambos UP |
| Streaming `/health` | Ambos rechazaron TCP en 8083 | 9283 respondió 503, único backend macos DOWN |
| Stats | — | 9299 respondió 200 |

SSH en modo BatchMode y con clave de host verificada devolvió 255 para `tecflix@192.168.64.2`. El servidor rechazó la autenticación. El espacio libre y el commit dentro de Ubuntu quedaron sin verificar.

## Aceptación histórica en el Mac sobre PostgreSQL, MongoDB y HLS desechables

```bash
export PATH="/opt/homebrew/opt/postgresql@17/bin:$PATH"
TECFLIX_DISPOSABLE_DATABASES=1 python3 scripts/tecflix_v2_repository_fixture.py postgres \
  python3 scripts/tecflix_v2_functional_lab.py --users build/coverage-v2/users/user-service \
  --metadata build/metadata-mongo/metadata-service --streaming build/coverage-v2/streaming/tecflix-api \
  --docker-proxy --skip-browser
```

**PASS, código 0.** El log local está en `build/v2-cierre-apis-final.log`. Las etiquetas macos/ubuntu en este comando identifican A/B en un proxy desechable. Los dos procesos se ejecutaron en el Mac.

| Paso | Observación |
|---|---|
| Base accesible sin esquema | GET /health 200 y GET /ready 503. Las tablas y función existían en la otra base del fixture. |
| Registro y login | POST /api/users en A → 201. POST /api/auth/login en B → 200. En ventana estable, 3 respuestas de cada backend por X-Tecflix-Backend. |
| Cuota | A reservó 400 bytes. B recibió el mismo operationId antes y después de la caída y devolvió 400 en ambos casos. A liberó la reserva tras el retorno y el contador llegó a 0. |
| Caída de A | 6/6 sondas finales a B. Una sonda falló durante la transición; hubo un error durante el calentamiento inicial del proxy. El login por el proxy respondió 200 a los 5,217 s de iniciar la parada, incluida la espera del verificador. GET /api/users/me → 200. |
| Retorno de A | Reparto final 3/3 y cero errores muestreados en el regreso. |
| HLS persistido | La API devolvió 202 al recibir la subida. A y B sirvieron los mismos bytes del manifiesto y de todos los segmentos. Se verificó el encabezado de transporte MPEG-TS. |
| Caída durante FFmpeg | Tras matar al escritor A, B rechazó abrir el volumen mientras vivía el hijo FFmpeg. Desde la caída de A hasta que B sirvió el manifiesto y sus segmentos pasaron 1,545 s, de los cuales 1,530 s transcurrieron tras liberar FFmpeg. |
| Retorno del escritor | A rechazó el volumen activo de B. Al retirar B, A sirvió ambos videos sin cambio de bytes. La cuota quedó en 175 112 bytes para dos archivos de 87 556 bytes. |

## Reproducción entre sistemas con autorización remota

Para los puertos de servicio previstos se puede ejecutar en primer plano, en cada nodo, `bash scripts/tecflix_v2_run_users.sh /ruta/nativa/user-service` con las mismas claves de autenticación y servicio, un rol de laboratorio PostgreSQL y la misma base escribible. Usa 8081 por defecto. El proceso se supervisa y se detiene por su propio handle. La configuración de HAProxy ya incluye esos dos destinos en 8081. Para comprobarlos, ejecutar `python3 scripts/tecflix_v2_failover_check.py --service users --phase both`.

La aceptación con inyección de fallos usa puertos nuevos para evitar que el proxy compartido envíe tráfico de desarrollo al fixture. Se necesita SSH por clave, el ejecutable nativo en la VM y autorización para procesos y reenvíos. El script crea en Ubuntu una carpeta privada, reenvía el socket de PostgreSQL del fixture y el puerto de metadata al loopback de Ubuntu. Los procesos remotos viven mientras su sesión de control está abierta. La prueba usa secretos efímeros transmitidos por entrada estándar. Puede ejecutarse primero con `--users-only`.

```bash
TECFLIX_DISPOSABLE_DATABASES=1 python3 scripts/tecflix_v2_repository_fixture.py postgres \
  python3 scripts/tecflix_v2_functional_lab.py --docker-proxy --skip-browser \
  --users build/coverage-v2/users/user-service --metadata build/metadata-mongo/metadata-service \
  --streaming build/coverage-v2/streaming/tecflix-api --ubuntu 192.168.64.2 \
  --ubuntu-users /ruta/linux/user-service --ubuntu-streaming /ruta/linux/tecflix-api \
  --mac-share /ruta/montaje-laboratorio --ubuntu-share /ruta/mismo-volumen
```

**Pendiente para streaming entre máquinas.** Las dos rutas deben apuntar al mismo volumen autorizado, con permisos de lectura y escritura sobre el directorio privado de la prueba para ambos usuarios. El verificador exige el mismo marcador aleatorio y prueba exclusión en ambas direcciones. Para habilitar un segundo destino de producción también hacen falta fencing durante partición y almacenamiento replicado. `/health` solo comprueba que el proceso responde. Una readiness de escritura distribuida debe verificar la autoridad del escritor, la identidad del volumen y su capacidad de escritura antes de aceptar cargas, además de acceso a cuotas cuando están habilitadas. Un sondeo HTTP favorable por sí solo no protege contra dos propietarios del volumen. Se conserva un solo destino en el backend de streaming.
