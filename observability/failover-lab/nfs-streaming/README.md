# NFSv4 temporal de streaming

El 29-11-2026 se construyó `tecflix-nfs-lab:396c1cc` desde el Dockerfile de esta carpeta. Ganesha arrancó en el contenedor `tecflix-nfs-921d`, con una red Docker dedicada y un volumen nuevo del mismo nombre. El único export de datos es `/videos`, respaldado por `/lab/videos` con modo 0700. Los accesos se mapean al usuario de laboratorio 1000. Se usa AUTH_SYS, que presupone clientes locales de confianza. El puerto TCP se publicó exclusivamente en 127.0.0.1:32049 del Mac y se reenvió al mismo puerto de loopback en Ubuntu mediante SSH. Se conservaron las configuraciones existentes del host y los montajes 9p.

**Resultado parcial.** macOS negoció NFS 4.0, TCP y locks (`nfsstat -m`). Sobre `build/nfs-mac-921d` se comprobó creación de un archivo temporal, escritura, fsync, lectura y adquisición individual de flock. Ubuntu tiene el túnel escuchando. Falta el montaje con sudo interactivo, la comprobación de identidad y la contención real entre clientes. La simulación de APT añadió rpcbind, keyutils y libnfsidmap1 además de nfs-common; no se instalaron paquetes. Se propone primero el montaje directo con el cliente del kernel.

En la consola de Ubuntu:

```bash
sudo mkdir -p /mnt/tecflix-nfs-921d
sudo mount -i -t nfs4 -o vers=4.0,proto=tcp,port=32049,addr=127.0.0.1,nosuid,nodev 127.0.0.1:/videos /mnt/tecflix-nfs-921d
findmnt -M /mnt/tecflix-nfs-921d -o TARGET,SOURCE,FSTYPE,OPTIONS
```

Tras confirmar el montaje NFSv4 del mismo export, desde la raíz del checkout del Mac:

```bash
python3 scripts/tecflix_v2_share_check.py tecflix@192.168.64.2 "$PWD/build/nfs-mac-921d" /mnt/tecflix-nfs-921d
```

Cualquier fallo impide iniciar el relevo. Un resultado positivo cubre dos clientes conectados. La autoridad que revoca la escritura durante una partición y la continuidad ante pérdida del Mac requieren pruebas independientes.

## Reversión

Primero cerrar los procesos del fixture en ambos clientes. Mantener el túnel y Ganesha activos hasta desmontar los dos clientes; si el volumen está ocupado, identificar al usuario del montaje antes de continuar.

1. En Ubuntu, si está montado, ejecutar `sudo umount /mnt/tecflix-nfs-921d`. Retirar el punto vacío con `sudo rmdir /mnt/tecflix-nfs-921d` solo si se creó para esta prueba.
2. En el Mac, desde la raíz del checkout, ejecutar `umount "$PWD/build/nfs-mac-921d"` y `rmdir "$PWD/build/nfs-mac-921d"`.
3. Cerrar el túnel propio con `ssh -S "$PWD/build/nfs-921d.ctl" -O exit tecflix@192.168.64.2`.
4. Ejecutar `docker stop tecflix-nfs-921d`, después `docker rm tecflix-nfs-921d` y `docker network rm tecflix-nfs-921d`. El volumen nombrado conserva sus datos. Su eliminación requiere confirmar que ya se pueden descartar.
