#!/usr/bin/env python3
"""Cobertura de LINEAS de streaming: perfiles separados por ejecutable.

No modifica archivos fuente ni los perfiles oficiales `coverage.profdata`.
Genera un LCOV agregado por union de lineas instrumentadas. Solo se usa
para streaming de Tecflix V2; no sustituye cobertura de ramas/funciones.
"""

import argparse
from collections import defaultdict
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

# Mapeo segun CMakeLists.txt de la rama V2 revisada.
TESTS = {
    "StreamingAuthHttp": "streaming-auth-tests",
    "QuotaClientHttp": "quota-client-tests",
    "UploadRecordStore": "upload-record-store-tests",
    "StreamingQuotaIntegration": "streaming-quota-integration-tests",
    "StreamingStartup": "tecflix-api",
}
IGNORE = r"(/_deps/|/third_party/|/tests/|/Applications/|/Library/Developer/|/opt/homebrew/|^/usr/)"


def llvm(name):
    return ["xcrun", name] if shutil.which("xcrun") else [name]


def run(argv, *, env=None):
    result = subprocess.run(argv, capture_output=True, text=True, errors="replace", env=env)
    if result.stderr.strip():
        print(result.stderr.strip(), file=sys.stderr)
    if result.returncode:
        if result.stdout:
            print(result.stdout[-12000:], file=sys.stderr)
        raise RuntimeError(f"Fallo (salida {result.returncode}): {' '.join(map(str, argv))}")
    if "mismatched data" in result.stderr or "hash-mismatch" in result.stderr:
        raise RuntimeError(f"El perfil individual contiene funciones incompatibles: {' '.join(map(str, argv))}")
    return result.stdout


def parse_lcov(source, coverage, *, root):
    """Agrega lineas por ruta; una linea esta cubierta si la ejecuto alguna suite.

    El conteo para cada (archivo, linea) se acumula, NO se suman totales
    de diferentes binarios, ya que eso contaria lineas de produccion repetidas.
    """
    current = None
    ignore = re.compile(IGNORE)
    records = 0
    for text in source.splitlines():
        if text.startswith("SF:"):
            path = Path(text[3:]).resolve()
            # Rechazar archivos de fuera del workspace y filtros identicos al recolector V2.
            try:
                path.relative_to(root)
            except ValueError:
                current = None
                continue
            current = None if ignore.search(str(path)) else path
            if current is not None:
                records += 1
        elif text.startswith("DA:") and current is not None:
            parts = text[3:].split(",")
            if len(parts) < 2:
                raise ValueError(f"Linea LCOV invalida: {text}")
            lineno, hits = int(parts[0]), int(parts[1])
            if lineno <= 0 or hits < 0:
                raise ValueError(f"Linea LCOV invalida: {text}")
            coverage[current][lineno] += hits
        elif text == "end_of_record":
            current = None
    return records


def emit_reports(build, root, coverage):
    total_lines = sum(len(lines) for lines in coverage.values())
    covered_lines = sum(sum(hit > 0 for hit in lines.values()) for lines in coverage.values())
    if not total_lines:
        raise RuntimeError("No hay lineas de codigo de produccion en los archivos LCOV")
    lc = build / "coverage.streaming.aislada.lcov"
    txt = build / "coverage.streaming.aislada.txt"
    report = []
    with lc.open("w", encoding="utf-8") as output:
        for path, lines in sorted(coverage.items(), key=lambda item: str(item[0])):
            good = sum(hit > 0 for hit in lines.values())
            report.append(f"{path.relative_to(root)}: {good}/{len(lines)} ({good / len(lines):.2%})")
            output.write("TN:Tecflix Streaming (perfiles individuales)\n")
            output.write(f"SF:{path}\n")
            for lineno, hits in sorted(lines.items()):
                output.write(f"DA:{lineno},{hits}\n")
            output.write(f"LF:{len(lines)}\nLH:{good}\nend_of_record\n")
    report.append(f"TOTAL: {covered_lines}/{total_lines} lineas ({covered_lines / total_lines:.2%})")
    report.append("METODO: union de lineas LCOV de 5 pruebas ejecutadas con perfiles independientes")
    txt.write_text("\n".join(report) + "\n", encoding="utf-8")
    print("\n".join(report))
    print(f"\nReportes: {txt}\n          {lc}")
    return covered_lines * 100 >= total_lines * 90


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path, help="build/v2-streaming-audit")
    opts = parser.parse_args()
    build = opts.build.resolve()
    cache = build / "CMakeCache.txt"
    if not cache.is_file():
        raise RuntimeError(f"No se encontro CMakeCache.txt en {build}")
    match = re.search(r"^CMAKE_HOME_DIRECTORY:INTERNAL=(.+)$", cache.read_text(), re.M)
    if not match:
        raise RuntimeError("No se encontro CMAKE_HOME_DIRECTORY en CMakeCache.txt")
    root = Path(match.group(1)).resolve()
    tests_raw = run(["ctest", "--test-dir", str(build), "--show-only=json-v1"])
    actual = {t["name"] for t in json.loads(tests_raw)["tests"]}
    missing = set(TESTS) - actual
    if missing:
        raise RuntimeError(
            f"Faltan pruebas CTest obligatorias para cobertura: {sorted(missing)}. "
            f"Presentes: {sorted(actual)}")
    if actual != set(TESTS):
        raise RuntimeError(f"La lista CTest difiere de la version revisada. Presentes: {sorted(actual)}. Esperadas: {sorted(TESTS)}")
    for test, binary in TESTS.items():
        exe = build / binary
        if not exe.is_file() or not os.access(exe, os.X_OK):
            raise RuntimeError(f"No existe el ejecutable de {test}: {exe}")

    profiles_dir = Path(tempfile.mkdtemp(prefix="coverage-streaming-aislada-", dir=build))
    print(f"Directorio de perfiles para auditoria: {profiles_dir}", flush=True)
    coverage = defaultdict(lambda: defaultdict(int))
    for test, binary in TESTS.items():
        print(f"\n=== {test} -> {binary} ===", flush=True)
        folder = profiles_dir / test
        folder.mkdir()
        env = os.environ.copy()
        env["LLVM_PROFILE_FILE"] = str(folder / "%m-%p.profraw")
        result = run(["ctest", "--test-dir", str(build), "-R", f"^{re.escape(test)}$", "--output-on-failure"], env=env)
        print(result.strip(), flush=True)
        raw = sorted(folder.glob("*.profraw"))
        if not raw:
            raise RuntimeError(f"La prueba {test} no produjo archivos .profraw")
        profile = folder / "profile.profdata"
        run([*llvm("llvm-profdata"), "merge", "-sparse", *(str(p) for p in raw), "-o", str(profile)])
        lcov = run([*llvm("llvm-cov"), "export", str(build / binary),
                    f"-instr-profile={profile}", "-format=lcov", f"-ignore-filename-regex={IGNORE}"])
        (folder / "coverage.lcov").write_text(lcov, encoding="utf-8")
        files = parse_lcov(lcov, coverage, root=root)
        if not files:
            raise RuntimeError(f"La exportacion LCOV de {test} no contenia archivos de codigo de produccion")
        print(f"Archivos de produccion instrumentados: {files}", flush=True)

    passed = emit_reports(build, root, coverage)
    print("\nMeta del 90%:", "ALCANZADA" if passed else "PENDIENTE")
    return 0 if passed else 1


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (RuntimeError, ValueError, subprocess.SubprocessError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        sys.exit(2)
