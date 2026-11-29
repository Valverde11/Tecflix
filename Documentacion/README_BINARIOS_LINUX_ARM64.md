# Ejecutables Tecflix para Ubuntu ARM64

En Actions → Tecflix V2 CI selecciona una ejecución del commit deseado, comprueba el resultado de `linux-arm64` y descarga el artefacto `tecflix-v2-linux-aarch64`. Dentro del ZIP se encuentra el tar.gz que conserva el bit de ejecución. El job anterior a esta incorporación solo publicaba macOS.

Descomprime en una carpeta nueva. Comprueba la arquitectura, el manifiesto y las dependencias antes de iniciar las APIs.

```bash
uname -sm
tar -xzf tecflix-v2-linux-aarch64.tar.gz
cd tecflix-v2-linux-aarch64
sha256sum -c SHA256SUMS
for bin in user-service metadata-service tecflix-api; do
  test -x "$bin" && file "$bin" && ldd "./$bin" || exit 1
done
```

Se espera Linux aarch64, tres ELF AArch64 y todas las bibliotecas resueltas. Conserva `lib/` junto a los ejecutables. El paquete incorpora las bibliotecas C++ libpqxx 7.10.2, mongocxx y bsoncxx 3.10.2 y sus licencias. Ubuntu 24.04 aporta glibc, libstdc++, libpq, libmongoc y libbson con sus dependencias transitivas. FFmpeg debe estar en PATH para transcodificar. Los archivos `*.ldd`, `*.file` y `toolchain.txt` identifican la combinación concreta. Una Ubuntu con otra ABI requiere comprobar esas dependencias.

El workflow usa el runner estándar nativo `ubuntu-24.04-arm`, Clang, Ninja y Release. Compila únicamente los tres ejecutables, con PostgreSQL y MongoDB habilitados y telemetría OTLP opcional desactivada para este paquete. El smoke extrae el archivo y usa un PostgreSQL privado y MongoDB desechable. Exige 200 en usuarios y metadata en `/ready` y en streaming en `/health`. La transcodificación y la conmutación de escritor se comprueban en el laboratorio funcional separado. La publicación queda condicionada al smoke. El repositorio era público al consultar Actions. GitHub incluye este runner en su oferta estándar para repositorios públicos. [Runners de GitHub](https://docs.github.com/en/actions/reference/runners/github-hosted-runners)

Para repetir el smoke en Ubuntu, desde el checkout del mismo commit, con PostgreSQL local en PATH (incluido initdb), Python 3 y Docker o mongod disponibles, ejecuta como usuario ordinario:

```bash
export PATH="$(pg_config --bindir):$PATH"
python3 scripts/tecflix_v2_repository_fixture.py postgres \
  python3 scripts/tecflix_v2_binary_smoke.py /ruta/tecflix-v2-linux-aarch64
```

Para el despliegue real configura los secretos de los servicios fuera del paquete, las URI privadas de datos y el volumen de streaming conforme a la guía operativa. La prueba de arranque crea su propia configuración temporal.
