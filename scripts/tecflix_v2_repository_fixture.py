#!/usr/bin/env python3
"""Run repository tests against an engine initialized in a private temporary directory."""
import os
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from urllib.parse import quote


def postgres(root, env, command):
    pg_bin = Path(shutil.which("initdb")).parent
    pg_data = root / "cluster"
    env.update(PGHOST=str(root), PGUSER="tecflix_test", PGDATABASE="postgres", PGPORT="5432")
    subprocess.run([pg_bin / "initdb", "-A", "trust", "-U", env["PGUSER"], "-D", pg_data],
                   env=env, check=True, stdout=subprocess.DEVNULL)
    control = [pg_bin / "pg_ctl", "-D", pg_data, "-w"]
    subprocess.run([*control, "-l", root / "postgres.log", "-o", "-h '' -k " + str(root),
                    "start"], env=env, check=True, stdout=subprocess.DEVNULL)
    try:
        schema = Path(__file__).resolve().parents[1] / "infraestructure/postgres-v2/init"
        subprocess.run([pg_bin / "psql", "-X", "-v", "ON_ERROR_STOP=1", "-f",
                        schema / "001_schema.sql", "-f", schema / "002_quota_transaction.sql"],
                       env=env, check=True, stdout=subprocess.DEVNULL)
        subprocess.run(command, env=env, check=True)
    finally:
        subprocess.run([*control, "-m", "fast", "stop"], env=env, check=True,
                       stdout=subprocess.DEVNULL)


def mongo(root, env, command):
    with socket.socket() as reservation:
        reservation.bind(("127.0.0.1", 0))
        port = reservation.getsockname()[1]
    address = root / f"mongodb-{port}.sock"
    db = subprocess.Popen(["mongod", "--bind_ip", "127.0.0.1", "--port", str(port),
                           "--dbpath", str(root), "--unixSocketPrefix", str(root),
                           "--logpath", str(root / "mongo.log")], env=env)
    try:
        for _ in range(120):
            if db.poll() is not None:
                raise RuntimeError("MongoDB de prueba terminó antes de escuchar")
            if address.exists():
                break
            time.sleep(0.2)
        else:
            raise RuntimeError("MongoDB de prueba no habilitó su socket")
        env["TECF_TEST_MONGO_URI"] = (
            f"mongodb://{quote(str(address), safe='')}/?serverSelectionTimeoutMS=5000"
        )
        subprocess.run(command, env=env, check=True)
    finally:
        if db.poll() is None:
            db.terminate()
            try:
                db.wait(timeout=20)
            except subprocess.TimeoutExpired:
                db.kill()
                db.wait()


if __name__ == "__main__":
    engine, *test_command = sys.argv[1:]
    fixture = {"postgres": postgres, "mongo": mongo}[engine]
    environment = {key: value for key, value in os.environ.items()
                   if not key.startswith(("PG", "MONGO", "TECF_TEST_"))}
    # Keep the Unix socket path below macOS's sockaddr_un limit.
    with tempfile.TemporaryDirectory(prefix="tfx-test-", dir="/tmp") as folder:
        fixture(Path(folder), environment, test_command)
