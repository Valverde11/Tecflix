#!/usr/bin/env python3
"""Directed recovery of a real FFmpeg job on the Ubuntu node, using a private PG fixture."""
from contextlib import ExitStack
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import select
import shlex
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from urllib.request import Request, urlopen


def on_ubuntu(release, pgdir):
    from tecflix_v2_metadata_continuidad import expect, request
    from tecflix_v2_mongo_replica_lab import available_ports, stop, wait_for

    users_port, writer_port, standby_port = available_ports(3)
    users = f"http://127.0.0.1:{users_port}"
    with tempfile.TemporaryDirectory(prefix="tecflix-hls-") as folder, ExitStack() as cleanup:
        root = Path(folder)
        storage = root / "videos"
        child_file = root / "encoder.pid"
        config = dict(PATH=os.defpath, AUTH_SECRET=secrets.token_hex(32), SERVICE_SECRET=secrets.token_hex(32),
                      TECFLIX_STORAGE=str(storage), TECFLIX_STREAMING_EXCLUSIVE_STORAGE="1",
                      TECFLIX_ENABLE_QUOTAS="1", TECFLIX_USER_SERVICE_HOST="127.0.0.1",
                      TECFLIX_USER_SERVICE_PORT=str(users_port), TECFLIX_USER_STORAGE="postgres",
                      PGHOST=pgdir, PGPORT="5432", PGDATABASE="postgres", PGUSER="tecflix_test")
        def start(binary, **env):
            proc = subprocess.Popen([release / binary], cwd=root, stdout=subprocess.DEVNULL,
                                    stderr=subprocess.DEVNULL, env=dict(config, **env))
            cleanup.callback(stop, proc)
            return proc

        def health(base, path):
            try:
                return request(base, "GET", path)[0] == 200
            except RuntimeError:
                return False

        start("user-service", PORT=str(users_port))
        wait_for("PostgreSQL del fixture", lambda: health(users, "/ready"))
        credentials = {"username": "lab_" + secrets.token_hex(4), "password": secrets.token_urlsafe(20)}
        account = expect(users, "POST", "/api/users", 201, data=dict(credentials, email="lab@example.test"))
        token = expect(users, "POST", "/api/auth/login", 200, data=credentials)["token"]
        ffmpeg = shutil.which("ffmpeg")
        clip = root / "input.mp4"
        subprocess.run([ffmpeg, "-v", "error", "-f", "lavfi", "-i", "testsrc2=size=160x90:rate=20",
                        "-t", "16", "-c:v", "libx264", "-threads", "2", str(clip)], check=True)
        wrapper = root / "encoder"
        wrapper.write_text('#!/bin/sh\necho $$ > "$LAB_PID"\nexec /usr/bin/ffmpeg -re "$@"\n')
        wrapper.chmod(0o700)
        writer = start("tecflix-api", TECFLIX_PORT=str(writer_port), TECFLIX_FFMPEG=str(wrapper),
                       LAB_PID=str(child_file))
        first, second = [f"http://127.0.0.1:{p}" for p in (writer_port, standby_port)]
        wait_for("streaming Ubuntu", lambda: health(first, "/health"))
        headers = {"Authorization": "Bearer " + token}
        with urlopen(Request(first + "/api/videos", data=clip.read_bytes(),
                             headers={**headers, "Content-Type": "application/octet-stream"}), timeout=10) as r:
            if r.status != 202:
                raise RuntimeError("La subida no devolvió 202")
            video = json.load(r)["id"]
        route = "/api/videos/" + video
        wait_for("PID del encoder", child_file.is_file)
        pid = int(child_file.read_text())
        pidfd = os.pidfd_open(pid)
        cleanup.callback(os.close, pidfd)
        def kill_encoder():
            try:
                signal.pidfd_send_signal(pidfd, signal.SIGKILL)
            except ProcessLookupError:
                pass
        cleanup.callback(kill_encoder)
        def encoding():
            executable = Path(f"/proc/{pid}/exe")
            source = storage / video / "source.bin"
            return (executable.exists() and executable.resolve() == Path(ffmpeg).resolve()
                    and any(fd.resolve() == source for fd in Path(f"/proc/{pid}/fd").glob("*")))
        wait_for("FFmpeg real leyendo el original", encoding, timeout=10)
        signal.pidfd_send_signal(pidfd, signal.SIGSTOP)
        crash = time.monotonic()
        writer.kill()
        writer.wait(timeout=5)
        blocked = subprocess.run([release / "tecflix-api"], cwd=root, env=dict(config, TECFLIX_PORT=str(standby_port)),
                                 stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, timeout=5)
        if blocked.returncode != 1 or b"bloqueo exclusivo" not in blocked.stderr:
            raise RuntimeError("El FFmpeg huérfano no excluyó al segundo escritor")
        print("PASS caída de API con FFmpeg real; el hijo conservó el lock", flush=True)
        kill_encoder()
        if not select.select([pidfd], [], [], 5)[0]:
            raise RuntimeError("FFmpeg sigue activo; se cancela la promoción")
        start_backup = start("tecflix-api", TECFLIX_PORT=str(standby_port))
        def ready_video():
            if start_backup.poll() is not None:
                raise RuntimeError("El escritor de recuperación terminó")
            return health(second, "/health") and request(second, "GET", route, token) == (200, {"status":"ready"})
        wait_for("trabajo recuperado", ready_video)
        def fetch(base, path):
            with urlopen(Request(base + route + "/" + path, headers=headers), timeout=8) as r:
                return r.read()
        def hls(base):
            manifest = fetch(base, "index.m3u8")
            lines = manifest.decode().splitlines()
            segments = [line for line in lines if line and not line.startswith("#")]
            if (lines[0] != "#EXTM3U" or lines[-1] != "#EXT-X-ENDLIST" or len(segments) < 2
                    or any(not re.fullmatch(r"segments/segment_[0-9]{5}\.ts", s) for s in segments)):
                raise RuntimeError("Manifiesto VOD multisegmento inválido")
            return manifest, {name:fetch(base, name) for name in segments}
        manifest, chunks = hls(second)
        elapsed = time.monotonic() - crash
        # Decode the served playlist and every downloaded segment, including the last frame.
        playback = root / "playback"
        (playback / "segments").mkdir(parents=True)
        (playback / "index.m3u8").write_bytes(manifest)
        for name, body in chunks.items():
            (playback / name).write_bytes(body)
        decoded = subprocess.check_output([ffmpeg, "-nostdin", "-v", "error", "-xerror", "-i",
                    str(playback / "index.m3u8"), "-map", "0:v:0", "-f", "framemd5", "-"], timeout=20)
        frames = sum(bool(line) and not line.startswith(b"#") for line in decoded.splitlines())
        if frames != 320:
            raise RuntimeError(f"Decodificación incompleta: {frames}/320")
        def charged():
            return expect(users, "GET", f"/api/users/{account['id']}/quota", 200, token)["usedBytes"]
        if charged() != clip.stat().st_size:
            raise RuntimeError("El relevo no conservó la cuota")
        stop(start_backup)
        start("tecflix-api", TECFLIX_PORT=str(writer_port))
        wait_for("retorno del escritor", lambda: health(first, "/health"))
        if hls(first) != (manifest, chunks) or charged() != clip.stat().st_size:
            raise RuntimeError("El retorno cambió el HLS o la cuota")
        print(f"PASS Ubuntu: {len(chunks)} segmentos, {frames} cuadros, HLS idéntico tras retorno, "
              f"cuota={clip.stat().st_size} bytes; caída a HLS completo={elapsed:.3f}s")
        print("SHA256 manifiesto", hashlib.sha256(manifest).hexdigest())
        for name, body in chunks.items():
            print(name, len(body), hashlib.sha256(body).hexdigest())


if __name__ == "__main__":
    if len(sys.argv) == 5 and sys.argv[1] == "--worker":
        sys.path.insert(0, sys.argv[4])
        on_ubuntu(Path(sys.argv[2]), sys.argv[3])
    elif len(sys.argv) == 4:
        from tecflix_v2_remote_lab import RemoteLab
        pgdir = Path(os.environ.get("PGHOST", ""))
        sock = pgdir / ".s.PGSQL.5432"
        if pgdir.parent != Path("/tmp") or not pgdir.name.startswith("tfx-test-") or not sock.is_socket():
            raise SystemExit("Invocar desde tecflix_v2_repository_fixture.py postgres")
        host, release_dir, repo = sys.argv[1:]
        with ExitStack() as cleanup:
            remote = RemoteLab(host, sock, None, cleanup)
            args = ["python3", "-u", "-", "--worker", release_dir, remote.folder, str(Path(repo) / "scripts")]
            subprocess.run([*remote.ssh, host, shlex.join(args)], input=Path(__file__).read_bytes(),
                           check=True, timeout=150)
    else:
        raise SystemExit("Uso: HOST_SSH DIRECTORIO_RELEASE REPOSITORIO_UBUNTU")
