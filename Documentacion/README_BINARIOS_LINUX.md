# Ejecutables Tecflix para Ubuntu (ARM64 y x86_64)

En Actions → Tecflix V2 CI selecciona una ejecución del commit deseado, comprueba el resultado de `linux-aarch64` o `linux-x86_64` según `uname -m` de la máquina y descarga el artefacto `tecflix-v2-linux-aarch64` o `tecflix-v2-linux-x86_64`. Dentro del ZIP se encuentra el tar.gz que conserva el bit de ejecución. Los ejemplos usan aarch64; en x86_64 cambia el nombre.

Descomprime en una carpeta nueva. Comprueba la arquitectura, el manifiesto y las dependencias antes de iniciar las APIs.

```bash
uname -sm
tar -xzf tecflix-v2-linux-aarch64.tar.gz
cd tecflix-v2-linux-aarch64
sha256sum -c SHA256SUMS
for bin in user-service metadata-service tecflix-api tecflix-loadtest; do
  test -x "$bin" && file "$bin" && ldd "./$bin" || exit 1
done
```

Se espera la arquitectura del paquete, cuatro ELF de 64 bits (las tres APIs y el cliente de carga) y todas las bibliotecas resueltas. Conserva `lib/` junto a los ejecutables. El paquete incorpora las bibliotecas C++ libpqxx 7.10.2, mongocxx y bsoncxx 3.10.2 y sus licencias. El paquete incorpora también los SONAME exactos libmongoc-1.0.so.0, libbson-1.0.so.0, libmongocrypt.so.0 y libutf8proc.so.3 de la distribución de compilación, con sus avisos en `licenses/`. Mantén `lib/` junto a los ejecutables. No se requiere instalar los drivers Mongo en el destino.

El objetivo Linux es Ubuntu 24.04 con la arquitectura del archivo. El cargador ELF, glibc, libstdc++, libgcc, libpq5, OpenSSL 3, SASL, Snappy, zstd y zlib, junto con sus dependencias de distribución (incluidas Kerberos y LDAP de libpq), son del sistema. En un runtime Noble limpio:

```bash
sudo apt-get update
sudo apt-get install libpq5 libstdc++6 libssl3t64 libsasl2-2 libsnappy1v5 libzstd1 zlib1g ffmpeg
```

FFmpeg debe estar en PATH para transcodificar. PostgreSQL y MongoDB son servicios de datos configurados por separado. La validación de 26.04 ARM64 en la VM requiere repetir el smoke con ese mismo tar. Los archivos `*.ldd`, `*.file` y `toolchain.txt` identifican la combinación concreta. Una Ubuntu con otra ABI requiere comprobar esas dependencias.

El workflow usa los runners estándar nativos `ubuntu-24.04-arm` y `ubuntu-24.04`, Clang, Ninja y Release. Compila las tres APIs y `tecflix-loadtest`, con PostgreSQL y MongoDB habilitados y telemetría OTLP opcional desactivada para este paquete. El smoke extrae el archivo y usa un PostgreSQL privado y MongoDB desechable. Exige 200 en usuarios y metadata en `/ready` y en streaming en `/health`. La transcodificación y la conmutación de escritor se comprueban en el laboratorio funcional separado. La publicación queda condicionada al smoke. El repositorio era público al consultar Actions. GitHub incluye estos runners en su oferta estándar para repositorios públicos. [Runners de GitHub](https://docs.github.com/en/actions/reference/runners/github-hosted-runners)

Para repetir el smoke en Ubuntu, desde el checkout del mismo commit, con PostgreSQL local en PATH (incluido initdb), Python 3 y Docker o mongod disponibles, ejecuta como usuario ordinario:

```bash
export PATH="$(pg_config --bindir):$PATH"
python3 scripts/tecflix_v2_repository_fixture.py postgres \
  python3 scripts/tecflix_v2_binary_smoke.py /ruta/tecflix-v2-linux-aarch64
```

Para el despliegue real configura los secretos de los servicios fuera del paquete, las URI privadas de datos y el volumen de streaming conforme a la guía operativa. La prueba de arranque crea su propia configuración temporal.
