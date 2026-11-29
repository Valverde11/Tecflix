"""Check bidirectional file identity and flock before starting an HA writer."""
import argparse
from contextlib import ExitStack, contextmanager
import fcntl
import json
import os
from pathlib import Path
import secrets
import select
import shutil
import shlex
import subprocess
import tempfile

from tecflix_v2_remote_lab import RemoteLab, ssh_options

REMOTE_CHECK = """
import fcntl, json, os, sys
from pathlib import Path
cfg = json.loads(sys.stdin.readline())
path = Path(cfg['file'])
if not path.is_file():
    sys.exit(2)
with path.open('r+b') as f:
    if f.read().decode() != cfg['challenge']:
        raise RuntimeError('Identidad del volumen incorrecta')
    try:
        fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        print('BLOCKED', flush=True)
    else:
        raise RuntimeError('Ubuntu obtuvo el lock mientras macOS era propietario')
    if sys.stdin.readline() != 'ACQUIRE\\n':
        sys.exit(2)
    fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
    f.seek(0)
    f.write(cfg['reply'].encode())
    f.flush()
    os.fsync(f)
    print('HELD', flush=True)
    if sys.stdin.readline() != 'RELEASE\\n':
        sys.exit(2)
"""


def check_share(storage, remote_storage, connection):
    challenge, reply = secrets.token_hex(32), secrets.token_hex(32)
    with ExitStack() as cleanup:
        with (storage / "volume-probe").open("x+b") as probe:
            probe.write(challenge.encode())
            probe.flush()
            os.fsync(probe)
            fcntl.flock(probe, fcntl.LOCK_EX | fcntl.LOCK_NB)
            proc = subprocess.Popen([*connection, shlex.join(["python3", "-c", REMOTE_CHECK])],
                                    stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
            cleanup.callback(proc.stdout.close)
            cleanup.callback(RemoteLab.close, proc)

            def exchange(command, expected):
                proc.stdin.write(command + "\n")
                proc.stdin.flush()
                if not select.select([proc.stdout], [], [], 8)[0] or proc.stdout.readline().strip() != expected:
                    raise RuntimeError(f"Falló la prueba de volumen en la fase {expected}")

            exchange(json.dumps(dict(file=str(remote_storage / "volume-probe"), challenge=challenge,
                                     reply=reply)), "BLOCKED")
            fcntl.flock(probe, fcntl.LOCK_UN)
            exchange("ACQUIRE", "HELD")
            probe.seek(0)
            if probe.read() != reply.encode():
                raise RuntimeError("macOS no observó la escritura de Ubuntu")
            try:
                fcntl.flock(probe, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                pass
            else:
                raise RuntimeError("macOS obtuvo el lock mientras Ubuntu era propietario")
            proc.stdin.write("RELEASE\n")
            proc.stdin.flush()
            if proc.wait(timeout=10) != 0:
                raise RuntimeError("Ubuntu no confirmó la liberación")
            fcntl.flock(probe, fcntl.LOCK_EX | fcntl.LOCK_NB)
    print("PASS volumen coherente y flock en ambas direcciones con los nodos conectados", flush=True)


@contextmanager
def shared_fixture(parent, nonce):
    root = Path(tempfile.mkdtemp(dir=parent, prefix="tecflix-stream-"))
    marker = root / "fixture-id"
    marker.write_text(nonce)
    try:
        yield root
        if marker.read_text() != nonce:
            raise RuntimeError("Cambió el volumen del fixture")
        # Cleanup runs after the API callbacks. Recheck for any orphan encoder.
        with (root / ".tecflix-writer.lock").open("r+b") as lock:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            shutil.rmtree(root)
    except BaseException:
        print(f"Fixture conservado tras la interrupción: {root}", flush=True)
        raise


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ssh_host")
    parser.add_argument("mac_share", type=Path)
    parser.add_argument("ubuntu_share", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=args.mac_share, prefix="tecflix-probe-") as folder:
        local = Path(folder)
        try:
            check_share(local, args.ubuntu_share / local.name, [*ssh_options(), args.ssh_host])
        except RuntimeError as exc:
            parser.exit(1, f"Relevo bloqueado: {exc}\n")
