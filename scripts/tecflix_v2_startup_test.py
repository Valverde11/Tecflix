#!/usr/bin/env python3
"""Exercise production startup and rejection using private directories and ports."""
import fcntl
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile

SECRET = "synthetic-configuration-for-startup-tests"


def fails(binary, folder, env, expected):
    result = subprocess.run([binary], cwd=folder, env=env, text=True, capture_output=True,
                            timeout=10, check=False)
    if result.returncode != 1 or expected not in result.stderr:
        raise AssertionError(f"Se esperaba salida 1 con {expected!r}; código {result.returncode}")


def run(binary, folder):
    env = {"LLVM_PROFILE_FILE": os.environ["LLVM_PROFILE_FILE"]} if "LLVM_PROFILE_FILE" in os.environ else {}
    fails(binary, folder, env, "AUTH_SECRET")
    env.update(AUTH_SECRET=SECRET, SERVICE_SECRET=SECRET)
    with socket.socket() as occupied:
        occupied.bind(("0.0.0.0", 0))
        occupied.listen()
        port = str(occupied.getsockname()[1])
        if binary.name == "tecflix-api":
            storage = folder / "videos"
            env.update(TECFLIX_ENABLE_QUOTAS="1", TECFLIX_ENABLE_METADATA_AUTH="1",
                       TECFLIX_STREAMING_EXCLUSIVE_STORAGE="1", TECFLIX_PORT=port,
                       TECFLIX_STORAGE=str(storage))
            fails(binary, folder, {**env, "SERVICE_SECRET": ""}, "SERVICE_SECRET")
            fails(binary, folder, {**env, "TECFLIX_USER_SERVICE_PORT": "bad"},
                  "Invalid TECFLIX_USER_SERVICE_PORT")
            fails(binary, folder, {**env, "TECFLIX_METADATA_PORT": "0"}, "Invalid TECFLIX_METADATA_PORT")
            storage.mkdir()
            with (storage / ".tecflix-writer.lock").open("w") as lock:
                fcntl.flock(lock, fcntl.LOCK_EX)
                fails(binary, folder, env, "bloqueo exclusivo")
            fails(binary, folder, env, "Could not start HTTP server")
        elif binary.name == "user-service":
            env.update(PORT=port, DATA_DIR=str(folder / "users"))
            fails(binary, folder, {**env, "TECFLIX_USER_STORAGE": "unknown"}, "file o postgres")
            fails(binary, folder, env, "No se pudo abrir el puerto")
        else:
            env.update(PORT=port, MONGO_URI=os.environ["TECF_TEST_MONGO_URI"], MONGO_DB="startup")
            fails(binary, folder, env, "No se pudo abrir el puerto")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="tecflix-startup-") as directory:
        run(Path(sys.argv[1]).resolve(), Path(directory))
