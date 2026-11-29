#!/usr/bin/env python3
"""Collect native LLVM line coverage for every production component."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

APPLICATIONS = ("user-service", "metadata-service", "tecflix-api")
IGNORE = r"(/_deps/|/third_party/|/tests/|/Applications/|/Library/Developer/|/opt/homebrew/|^/usr/)"


def llvm(tool):
    return ["xcrun", tool] if shutil.which("xcrun") else [tool]


def capture(command):
    result = subprocess.run(command, check=True, capture_output=True, text=True)
    if result.stderr:
        sys.stderr.write(result.stderr)
    if "mismatched data" in result.stderr:
        raise RuntimeError("LLVM detectó perfiles incompatibles")
    return result.stdout


def measure(build, application):
    ctest = ["ctest", "--test-dir", str(build)]
    tests = json.loads(capture([*ctest, "--show-only=json-v1"]))["tests"]
    if not tests:
        raise RuntimeError(f"No se encontraron pruebas en {build}")
    main = build / application
    binaries = set()
    for test in tests:
        for arg in test["command"]:
            candidate = Path(arg).resolve()
            if candidate.is_relative_to(build) and candidate.is_file() and os.access(candidate, os.X_OK):
                binaries.add(candidate)
    binaries.discard(main)
    if not binaries:
        raise RuntimeError(f"No se encontraron binarios de prueba en {build}")

    profiles = Path(tempfile.mkdtemp(prefix="coverage-profiles-", dir=build))
    env = dict(os.environ, LLVM_PROFILE_FILE=str(profiles / "%m-%p.profraw"))
    subprocess.run([*ctest, "--parallel", "4", "--output-on-failure"], check=True, env=env)
    inputs = sorted(profiles.glob("*.profraw"))
    if not inputs:
        raise RuntimeError(f"No se produjeron perfiles en {build}")
    profile = build / "coverage.profdata"
    capture([*llvm("llvm-profdata"), "merge", "-sparse", *inputs, "-o", profile])
    objects = [main, *(f"-object={binary}" for binary in sorted(binaries)),
               f"-instr-profile={profile}", f"-ignore-filename-regex={IGNORE}"]
    report = capture([*llvm("llvm-cov"), "report", *objects])
    (build / "coverage.txt").write_text(report)
    summary = capture([*llvm("llvm-cov"), "export", "-summary-only", *objects])
    (build / "coverage.json").write_text(summary)
    totals = json.loads(summary)["data"][0]["totals"]["lines"]
    covered, count = totals["covered"], totals["count"]
    if not count:
        raise RuntimeError(f"No se encontraron líneas instrumentadas en {build}")
    print(f"{build / 'coverage.txt'}: {covered}/{count} líneas ({covered / count:.2%})", flush=True)
    return covered * 100 >= count * 90


def main():
    builds = [Path(arg).resolve() for arg in sys.argv[1:]]
    if len(builds) != len(APPLICATIONS):
        raise SystemExit("Uso: BUILD_USUARIOS BUILD_METADATA BUILD_STREAMING")
    passed = []
    for build, app in zip(builds, APPLICATIONS):
        if app == "tecflix-api":
            # Las pruebas de streaming comparten funciones header-only de JSON.
            # Perfiles independientes evitan mezclar sus contadores LLVM.
            isolated = Path(__file__).with_name("tecflix_streaming_cobertura_aislada.py")
            subprocess.run([sys.executable, str(isolated), str(build)], check=True)
            passed.append(True)  # El script aislado falla si cobertura < 90 %.
        else:
            passed.append(measure(build, app))
    return 0 if all(passed) else 1


if __name__ == "__main__":
    sys.exit(main())
