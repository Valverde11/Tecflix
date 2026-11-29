# Evidencia de usuarios y streaming

## Inventario de solo lectura · 28-11-2026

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

## Aceptación de procesos sobre PostgreSQL, MongoDB y HLS desechables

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

**Pendiente entre máquinas.** Las dos rutas deben apuntar al mismo volumen autorizado, con permisos de lectura y escritura sobre el directorio privado de la prueba para ambos usuarios. El verificador exige el mismo marcador aleatorio y prueba exclusión en ambas direcciones. Para habilitar un segundo destino de producción también hacen falta fencing durante partición y almacenamiento replicado. `/health` solo comprueba que el proceso responde. Una readiness de escritura distribuida debe verificar la autoridad del escritor, la identidad del volumen y su capacidad de escritura antes de aceptar cargas, además de acceso a cuotas cuando están habilitadas. Un sondeo HTTP favorable por sí solo no protege contra dos propietarios del volumen. Se conserva un solo destino en el backend de streaming.
