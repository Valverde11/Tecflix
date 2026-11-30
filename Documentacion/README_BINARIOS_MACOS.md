# Distribución macOS ARM64

Extrae el tar del ZIP de Actions en una carpeta nueva. Usa macOS ARM64 con versión igual o posterior al máximo de los mínimos Mach-O declarado en `runtime.txt`. El valor depende del SDK, del target de compilación y de las bibliotecas incluidas. La prueba de ejecución acredita la versión concreta del host probado.

```bash
tar -xzf tecflix-v2-darwin-arm64.tar.gz
cd tecflix-v2-darwin-arm64
shasum -a 256 -c SHA256SUMS
cat runtime.txt
for f in user-service metadata-service tecflix-api tecflix-loadtest lib/*; do
  codesign --verify --strict "$f" || exit 1
done
pkg="$PWD"
(cd /tmp && "$pkg/tecflix-loadtest" --help)
```

Conserva los cuatro ejecutables y el directorio `lib/` juntos. El empaquetado copia recursivamente las dylibs requeridas por las versiones de PostgreSQL, libpqxx, Mongo C/C++ y OpenSSL usadas por el constructor. En `licenses/` se incluyen los avisos por fórmula y versión. Las referencias a frameworks de Apple y /usr/lib se satisfacen desde macOS. La firma ad hoc permite comprobar integridad local. La distribución no está notarizada.

Configura los secretos, PostgreSQL, MongoDB, puertos y almacenamiento según la guía operativa antes de iniciar cada servicio en su propia terminal. Instala FFmpeg para la transcodificación. Para comprobar las tres APIs con bases temporales en un host de pruebas con PostgreSQL (initdb y pg_ctl), mongod y Python 3, ejecuta desde la raíz del checkout:

```bash
python3 scripts/tecflix_v2_repository_fixture.py postgres python3 scripts/tecflix_v2_binary_smoke.py "$pkg"
```
