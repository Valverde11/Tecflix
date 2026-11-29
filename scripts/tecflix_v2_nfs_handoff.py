#!/usr/bin/env python3
"""Single streaming handoff on the mounted lab export; retain all NFS evidence."""
from contextlib import ExitStack
import fcntl
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import shlex
import shutil
import subprocess
import tempfile
import time
from urllib.request import Request, urlopen

from tecflix_v2_metadata_continuidad import expect, request
from tecflix_v2_mongo_replica_lab import available_ports, stop, wait_for
from tecflix_v2_remote_lab import RemoteLab, ssh_options
from tecflix_v2_share_check import check_share

ROOT = Path(__file__).resolve().parents[1]
MAC = ROOT / "build/nfs-mac-921d"
VM = Path("/mnt/tecflix-nfs-921d")
HOST = "tecflix@192.168.64.2"
BIN = "/home/tecflix/tecflix-v2-release/tecflix-v2-linux-aarch64/tecflix-api"


def run():
    ssh = [*ssh_options(), HOST]
    def ubuntu(*cmd):
        return subprocess.check_output([*ssh, shlex.join(cmd)], text=True, timeout=12).strip()
    mount = ubuntu("findmnt", "-M", str(VM), "-n", "-o", "SOURCE,FSTYPE,OPTIONS")
    local = subprocess.check_output(["mount"], text=True)
    if (not mount.startswith("127.0.0.1:/videos nfs4 rw,") or "port=32049" not in mount
            or f"127.0.0.1:/videos on {MAC} (nfs," not in local):
        raise RuntimeError("Montajes distintos del NFS del laboratorio")
    socket = Path(os.environ["PGHOST"]) / ".s.PGSQL.5432"
    if not socket.is_socket() or socket.parent.parent != Path("/tmp") or not socket.parent.name.startswith("tfx-test-"):
        raise RuntimeError("Se requiere el fixture PostgreSQL aislado")
    volume = Path(tempfile.mkdtemp(prefix="handoff-", dir=MAC))
    other = VM / volume.name
    print("Fixture conservado:", volume.name, flush=True)
    check_share(volume, other, ssh)
    nonce = secrets.token_hex(32)
    (volume / "fixture-id").write_text(nonce)
    users, a, b = available_ports(3)
    user_url, mac_url, vm_url = [f"http://{host}:{port}" for host, port in
                                 [("127.0.0.1", users), ("127.0.0.1", a), ("192.168.64.2", b)]]
    with tempfile.TemporaryDirectory() as work, ExitStack() as cleanup:
        remote = RemoteLab(HOST, socket, users, cleanup)
        env = dict(AUTH_SECRET=secrets.token_hex(32), SERVICE_SECRET=secrets.token_hex(32),
                   TECFLIX_ENABLE_QUOTAS="1", TECFLIX_USER_SERVICE_HOST="127.0.0.1",
                   TECFLIX_USER_SERVICE_PORT=str(users), TECFLIX_STREAMING_EXCLUSIVE_STORAGE="1",
                   TECFLIX_ENABLE_METADATA_AUTH="0")
        def start(binary, **options):
            p = subprocess.Popen([binary], cwd=work, env={**os.environ, **env, **options},
                                 stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            cleanup.callback(stop, p)
            return p
        def alive(url, path):
            try:
                return request(url, "GET", path)[0] == 200
            except RuntimeError:
                return False
        start(ROOT / "build/coverage-v2/users/user-service", PORT=str(users), TECFLIX_USER_STORAGE="postgres")
        wait_for("cuotas", lambda: alive(user_url, "/ready"))
        creds = dict(username="lab_" + secrets.token_hex(6), password=secrets.token_urlsafe(24))
        account = expect(user_url, "POST", "/api/users", 201, data=dict(creds, email="fixture@example.test"))
        token = expect(user_url, "POST", "/api/auth/login", 200, data=creds)["token"]
        headers = {"Authorization": "Bearer " + token}
        clip = Path(work) / "clip.mp4"
        subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "testsrc2=size=160x90:rate=20",
                        "-t", "16", "-c:v", "libx264", "-threads", "2", str(clip)], check=True)
        def mac_api(encoder):
            return start(ROOT / "build/coverage-v2/streaming/tecflix-api", TECFLIX_STORAGE=str(volume),
                         TECFLIX_PORT=str(a), TECFLIX_FFMPEG=str(encoder))
        def upload():
            with urlopen(Request(mac_url + "/api/videos", data=clip.read_bytes(),
                                 headers={**headers, "Content-Type":"application/octet-stream"}), timeout=12) as r:
                if r.status != 202:
                    raise RuntimeError("Falló la subida")
                return json.load(r)["id"]
        def media(url, video):
            path = "/api/videos/" + video
            wait_for("HLS listo", lambda: request(url, "GET", path, token) == (200, {"status":"ready"}))
            def fetch(name):
                with urlopen(Request(url + path + "/" + name, headers=headers), timeout=10) as r:
                    return r.read()
            manifest = fetch("index.m3u8")
            lines = manifest.decode().splitlines()
            names = [s for s in lines if s and not s.startswith("#")]
            if (lines[0] != "#EXTM3U" or lines[-1] != "#EXT-X-ENDLIST" or len(names) < 2
                    or any(not re.fullmatch(r"segments/segment_\d{5}\.ts", s) for s in names)):
                raise RuntimeError("HLS incompleto")
            result = {"index.m3u8": manifest, **{s:fetch(s) for s in names}}
            if any(not result[s] or result[s][0] != 0x47 for s in names):
                raise RuntimeError("Segmento MPEG-TS inválido")
            print(url, video, json.dumps({k:hashlib.sha256(v).hexdigest() for k,v in result.items()}), flush=True)
            return result
        def quota(n):
            used = expect(user_url, "GET", f"/api/users/{account['id']}/quota", 200, token)["usedBytes"]
            if used != n * clip.stat().st_size:
                raise RuntimeError("Cuota inconsistente")
            print("Cuota:", used, flush=True)

        # Slow this real encoder to leave time to observe the orphan holding the storage lock.
        enc = Path(work) / "encoder"
        enc.write_text("#!/bin/sh\nexec " + shlex.quote(shutil.which("ffmpeg")) + ' -re "$@"\n')
        enc.chmod(0o700)
        writer = mac_api(enc)
        wait_for("A", lambda: alive(mac_url, "/health"))
        saved = upload()
        before = media(mac_url, saved)
        quota(1)
        interrupted = upload()
        def mac_encoders():
            listing = subprocess.check_output(["ps","-axo","pid=,comm=,args="],text=True)
            return [line for line in listing.splitlines() if str(volume / interrupted / "source.bin") in line
                    and "ffmpeg" in line]
        wait_for("un FFmpeg de A para la subida", lambda: len(mac_encoders()) == 1)
        crash = time.monotonic()
        writer.kill()
        writer.wait(timeout=5)
        lock = other / ".tecflix-writer.lock"
        probe = """import fcntl,sys
with open(sys.argv[1],'r+b') as f:
 try: fcntl.flock(f,fcntl.LOCK_EX|fcntl.LOCK_NB)
 except BlockingIOError: print('BLOCKED')
 else: print('FREE')"""
        if ubuntu("python3", "-c", probe, str(lock)) != "BLOCKED" or len(mac_encoders()) != 1:
            raise RuntimeError("No se confirmó exclusión mientras vivía el FFmpeg de A")
        wait_for("terminación del FFmpeg huérfano", lambda: not mac_encoders())
        if ubuntu("python3", "-c", probe, str(lock)) != "FREE":
            raise RuntimeError("Lock no liberado: promoción cancelada")
        promotion = time.monotonic()
        # A different FFmpeg process on Linux must consume the interrupted source.
        wrapper = volume / "ubuntu-encoder"
        wrapper.write_text('#!/bin/sh\nexec /usr/bin/ffmpeg -re "$@"\n')
        wrapper.chmod(0o700)
        vm = remote.api(BIN, dict(env, TECFLIX_STORAGE=str(other), TECFLIX_PORT=str(b),
                        TECFLIX_FFMPEG=str(other / wrapper.name)), cleanup, str(other/"fixture-id"), nonce)
        wait_for("B", lambda: alive(vm_url, "/health") if vm.poll() is None else failed())
        processes = ubuntu("ps", "-C", "ffmpeg", "-o", "args=")
        if sum(str(other / interrupted / "source.bin") in line for line in processes.splitlines()) != 1:
            raise RuntimeError("No se identificó un único FFmpeg del fixture en Ubuntu")
        with (volume / lock.name).open("r+b") as f:
            try: fcntl.flock(f,fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError: pass
            else: raise RuntimeError("A adquirió el lock durante la recuperación en B")
        if media(vm_url, saved) != before:
            raise RuntimeError("HLS previo cambió en Ubuntu")
        recovered = media(vm_url, interrupted)
        end = time.monotonic()
        print(f"A→B caída a HLS {end-crash:.3f}s; promoción a HLS {end-promotion:.3f}s", flush=True)
        quota(2)
        failback = time.monotonic()
        remote.stop_writer(vm)
        if ubuntu("cat", str(other / "fixture-id")) != nonce or (volume / "fixture-id").read_text() != nonce:
            raise RuntimeError("Identidad perdida antes del retorno")
        mac_api(shutil.which("ffmpeg"))
        wait_for("A de retorno", lambda: alive(mac_url, "/health"))
        if media(mac_url, saved) != before or media(mac_url, interrupted) != recovered:
            raise RuntimeError("Integridad perdida en el retorno")
        print(f"B→A parada solicitada a HLS verificado {time.monotonic()-failback:.3f}s", flush=True)
        quota(2)
        print("PASS Mac → Ubuntu → Mac",flush=True)


def failed():
    raise RuntimeError("El proceso de Ubuntu terminó antes de servir")


if __name__ == "__main__":
    run()
