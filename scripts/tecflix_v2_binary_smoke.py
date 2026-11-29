#!/usr/bin/env python3
"""Start the packaged services with private databases, random ports and fresh storage."""
import argparse
from contextlib import ExitStack
import json
import os
from pathlib import Path
import secrets
import shutil
import subprocess
import tempfile
from urllib.request import urlopen

from tecflix_v2_mongo_replica_lab import available_ports, stop, wait_for


def run(bins):
    ports = available_ports(3)
    with tempfile.TemporaryDirectory(prefix="tecflix-smoke-") as folder, ExitStack() as cleanup:
        # The caller's private fixture already initialized users and quota_operations.
        if not os.environ.get("PGHOST", "").startswith("/tmp/tfx-test-"):
            raise ValueError("Ejecuta el smoke con el fixture PostgreSQL del repositorio")
        uri = os.environ.get("TECF_TEST_MONGO_URI")
        if not uri and shutil.which("mongod"):
            dbdir = Path(folder) / "mongo"
            dbdir.mkdir()
            port, = available_ports(1)
            db = subprocess.Popen(["mongod", "--bind_ip", "127.0.0.1", "--port", str(port),
                                   "--dbpath", str(dbdir), "--nounixsocket"],
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            cleanup.callback(stop, db)
            uri = f"mongodb://127.0.0.1:{port}/?serverSelectionTimeoutMS=15000"
        if not uri:
            container = subprocess.check_output([
                "docker", "run", "--rm", "-d", "--tmpfs", "/data/db", "--tmpfs", "/data/configdb",
                "-p", "127.0.0.1::27017", "mongo:8.0"], text=True).strip()
            cleanup.callback(subprocess.run, ["docker", "stop", container], check=True,
                             stdout=subprocess.DEVNULL)
            mapping = subprocess.check_output(["docker", "port", container, "27017/tcp"], text=True)
            host = mapping.strip()
            if not host.startswith("127.0.0.1:"):
                raise RuntimeError("Puerto MongoDB inesperado")
            uri = f"mongodb://{host}/?serverSelectionTimeoutMS=15000"
        env = dict(os.environ, AUTH_SECRET=secrets.token_hex(32), SERVICE_SECRET=secrets.token_hex(32),
                   TECFLIX_USER_STORAGE="postgres", MONGO_URI=uri, MONGO_DB="smoke_" + secrets.token_hex(8),
                   TECFLIX_STORAGE=folder + "/video", TECFLIX_STREAMING_EXCLUSIVE_STORAGE="1",
                   LLVM_PROFILE_FILE=folder + "/%m-%p.profraw")
        for name, port in zip(("user-service", "metadata-service", "tecflix-api"), ports):
            path = "/health" if name == "tecflix-api" else "/ready"
            proc = subprocess.Popen([bins / name], cwd=folder,
                                    env=dict(env, PORT=str(port), TECFLIX_PORT=str(port)),
                                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            cleanup.callback(stop, proc)

            def ready():
                if proc.poll() is not None:
                    raise RuntimeError(f"{name} terminó con código {proc.returncode}")
                try:
                    with urlopen(f"http://127.0.0.1:{port}{path}", timeout=2) as result:
                        return result.status == 200 and json.load(result)["status"] == (
                            "ready" if name == "user-service" else "ok")
                except OSError:
                    return False

            wait_for(name, ready, timeout=25)
            print(f"PASS {name} {path} HTTP 200", flush=True)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("bin_directory", type=Path)
    run(p.parse_args().bin_directory.resolve())
