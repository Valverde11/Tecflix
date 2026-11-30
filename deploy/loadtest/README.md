# Topología local para loadtest de Tecflix

El Compose single arranca un proceso por API. El Compose dual declara dos procesos de Users, Metadata y Streaming detrás de Nginx; `docker compose config -q` pasa. Sigue marcado **“provisional, solo valida la herramienta”**: ambos grupos comparten host, Mongo standalone y volúmenes locales. No demuestra disponibilidad física ni consistencia distribuida.
# Topología local para loadtest de Tecflix

El Compose single arranca un proceso por API. El Compose dual declara dos procesos de Users, Metadata y Streaming detrás de Nginx; `docker compose config -q` pasa. Sigue marcado **“provisional, solo valida la herramienta”**: ambos grupos comparten host, Mongo standalone y volúmenes locales. No demuestra disponibilidad física ni consistencia distribuida.

Nginx expone Users, Metadata y Streaming en 8081, 8082 y 8083 para single; dual usa 8181, 8182 y 8183. Compose comprueba `/health`; Nginx usa detección pasiva de fallos. Esta topología se admite solo para `login` y `read-only`.

## Start

Desde la raíz, genera secretos locales en la misma terminal para ambos proyectos. No se escriben al repositorio:

```bash
export AUTH_SECRET="$(openssl rand -hex 32)"
export SERVICE_SECRET="$(openssl rand -hex 32)"
```

Inicia single primero. Crea las redes single/dual, conecta Mongo a ambas y crea los volúmenes de prueba:

```bash
docker compose -p tecflix-loadtest-single \
  -f deploy/loadtest/docker-compose.single.yml up -d --build
docker compose -p tecflix-loadtest-single \
  -f deploy/loadtest/docker-compose.single.yml ps
```

Siembra una cuenta de prueba, el registro de Metadata y un video listo con el procedimiento autorizado del equipo. Termina antes de iniciar dual. Ambas topologías reutilizan los volúmenes Users/Streaming y la misma base Mongo para que login/read-only consulten el mismo fixture.

Inicia dual; el archivo declara dos instancias explícitas de cada API:

```bash
docker compose -p tecflix-loadtest-dual \
  -f deploy/loadtest/docker-compose.dual.yml up -d --build
docker compose -p tecflix-loadtest-dual \
  -f deploy/loadtest/docker-compose.dual.yml ps
```

Verifica ambos ingresos:

```bash
for port in 8081 8082 8083 8181 8182 8183; do
  curl --fail "http://127.0.0.1:${port}/health"
done
```

Ejecuta solo `login` o `read-only`. No subas, borres, edites metadata ni cambies cuotas mientras ambos proyectos estén arriba: Users y Streaming comparten almacenamiento sin coordinación de escritura; Metadata usa un Mongo standalone. Los JSON/CSV conservan la marca **“provisional, solo valida la herramienta”**.

Stop dual before single. Keep the volumes for repeat runs; `down -v` deletes the seeded databases and files:

```bash
docker compose -p tecflix-loadtest-dual \
  -f deploy/loadtest/docker-compose.dual.yml down
docker compose -p tecflix-loadtest-single \
  -f deploy/loadtest/docker-compose.single.yml down
```

Single y dual usan las mismas imágenes, secretos, entorno y volúmenes. El conteo local dual es 2/2/2, pero no equivale a dos máquinas ni a HA. No ejecutar `upload` hasta implementar y validar persistencia compartida, exclusión entre escritores y fencing.