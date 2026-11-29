"""Directed tests of the lab gate. Real flock between two processes on one host."""
import contextlib
import fcntl
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from tecflix_v2_remote_lab import RemoteLab
from tecflix_v2_share_check import check_share, shared_fixture


class StreamFenceTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        # Run the actual remote protocol locally with the same shell quoting as SSH.
        self.endpoint = object.__new__(RemoteLab)
        self.endpoint.ssh, self.endpoint.host = ["/bin/sh"], "-c"

    def test_shared_volume_and_exclusion_in_both_directions(self):
        check_share(self.root, self.root, ["/bin/sh", "-c"])

    def test_disjoint_directories_prevent_start(self):
        other = self.root / "other"
        other.mkdir()
        with self.assertRaisesRegex(RuntimeError, "prueba de volumen"):
            check_share(self.root, other, ["/bin/sh", "-c"])

    def test_lost_ack_or_transport_prevents_return(self):
        for cmd in (["true"], ["/bin/sh", "-c", "exit 255"]):
            with self.subTest(cmd=cmd), subprocess.Popen(cmd, stdin=subprocess.PIPE,
                                                         stdout=subprocess.PIPE, text=True) as child:
                with self.assertRaisesRegex(RuntimeError, "relevo cancelado"):
                    self.endpoint.stop_writer(child)

    def test_checked_shutdown_requires_writer_lock_on_remote(self):
        self.endpoint.tunnel = self
        self.poll = lambda: None
        script = self.root / "api"
        script.write_text('#!/bin/sh\nexec sleep 30\n')
        script.chmod(0o700)
        proof = self.root / "fixture-id"
        proof.write_text("volume")
        with (self.root / ".tecflix-writer.lock").open("wb") as lock:
            for held in (False, True):
                with self.subTest(held=held), contextlib.ExitStack() as cleanup:
                    if held:
                        fcntl.flock(lock, fcntl.LOCK_EX)
                    child = self.endpoint.api(script, {}, cleanup, str(proof), "volume")
                    if held:
                        with self.assertRaisesRegex(RuntimeError, "relevo cancelado"):
                            self.endpoint.stop_writer(child)
                    else:
                        self.endpoint.stop_writer(child)

    def test_unconfirmed_handoff_preserves_fixture(self):
        with self.assertRaisesRegex(RuntimeError, "interrumpido"):
            with shared_fixture(self.root, "volume") as storage:
                raise RuntimeError("interrumpido")
        self.assertEqual((storage / "fixture-id").read_text(), "volume")
