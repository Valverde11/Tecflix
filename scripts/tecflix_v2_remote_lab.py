"""Own an SSH child for exactly the lifetime of its stdin. No persistent remote services."""
import json
import shlex
import subprocess

SUPERVISE = """
import json, os, selectors, subprocess, sys
from pathlib import Path
from tempfile import TemporaryDirectory, TemporaryFile
cfg = json.loads(sys.stdin.readline())
with TemporaryDirectory(prefix="tecflix-api-lab-") as cwd, TemporaryFile() as log:
    if cfg.get("proof"):
        proof = Path(cfg["proof"])
        if not proof.is_file() or proof.read_text() != cfg["nonce"]:
            sys.exit(2)
    child = subprocess.Popen([cfg["binary"]], env={"PATH": os.defpath + ":" + os.environ.get("PATH", ""), **cfg["env"]}, cwd=cwd,
                             stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                             stderr=log)
    try:
        inputs = selectors.DefaultSelector()
        inputs.register(sys.stdin, selectors.EVENT_READ)
        while child.poll() is None:
            if inputs.select(0.2):
                break
    finally:
        if child.poll() is None:
            child.terminate()
            try:
                child.wait(timeout=5)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait()
    if child.returncode == 1 and cfg.get("proof"):
        log.seek(0)
        if b"bloqueo exclusivo del almacenamiento" not in log.read():
            sys.exit(2)
    sys.exit(child.returncode if child.returncode >= 0 else 128-child.returncode)
"""


class RemoteLab:
    def __init__(self, host, pg_socket, metadata_port, cleanup):
        self.ssh = ["ssh", "-T", "-o", "BatchMode=yes", "-o", "ConnectTimeout=5",
                    "-o", "StrictHostKeyChecking=yes", "-o", "UpdateHostKeys=no",
                    "-o", "ControlMaster=no", "-o", "ControlPath=none",
                    "-o", "ServerAliveInterval=5", "-o", "ServerAliveCountMax=2"]
        self.host = host
        self.folder = subprocess.check_output(
            [*self.ssh, host, "mktemp -d /tmp/tecflix-v2.XXXXXXXX"], text=True).strip()
        if not self.folder.startswith("/tmp/tecflix-v2.") or "/" in self.folder[5:]:
            raise RuntimeError("Directorio SSH temporal inesperado")
        # Local cluster accepts Unix sockets only. Metadata is exposed to the VM loopback.
        self.socket = self.folder + "/.s.PGSQL.5432"
        cleanup.callback(subprocess.run, [*self.ssh, host, shlex.join(["rmdir", self.folder])], check=True)
        cleanup.callback(subprocess.run, [*self.ssh, host, shlex.join(["unlink", self.socket])],
                         stderr=subprocess.DEVNULL)
        self.tunnel = subprocess.Popen([*self.ssh, "-o", "ExitOnForwardFailure=yes",
                                        "-R", f"{self.socket}:{pg_socket}", "-R",
                                        f"127.0.0.1:{metadata_port}:127.0.0.1:{metadata_port}",
                                        host, "cat >/dev/null"], stdin=subprocess.PIPE)
        cleanup.callback(self.close, self.tunnel)
        # The remote command starts after the remote forwarding requests were acknowledged.
        if subprocess.run([*self.ssh, host, "for i in 1 2 3 4 5; do test -S " +
                           shlex.quote(self.socket) + " && exit 0; sleep 1; done; exit 1"]).returncode:
            raise RuntimeError("PostgreSQL privado no está accesible desde la VM")

    @staticmethod
    def close(proc):
        if proc.stdin and not proc.stdin.closed:
            proc.stdin.close()
        try:
            proc.wait(timeout=12)
        except subprocess.TimeoutExpired:
            proc.terminate()
            proc.wait(timeout=6)

    def api(self, binary, env, cleanup, proof=None, nonce=None):
        if self.tunnel.poll() is not None:
            raise RuntimeError("Se perdió el túnel del laboratorio")
        proc = subprocess.Popen([*self.ssh, self.host, shlex.join(["python3", "-c", SUPERVISE])],
                                stdin=subprocess.PIPE, text=True)
        cleanup.callback(self.close, proc)
        proc.stdin.write(json.dumps(dict(binary=str(binary), env=env, proof=proof, nonce=nonce)) + "\n")
        proc.stdin.flush()
        return proc
