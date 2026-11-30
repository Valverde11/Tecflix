"""Relocate the Homebrew runtime closure, sign and audit the staged arm64 release."""
from pathlib import Path
import re
import shutil
import subprocess
import sys


def output(*args):
    return subprocess.check_output(args, text=True).strip()


def dependencies(path):
    lines = output("otool", "-arch", "arm64", "-L", path).splitlines()[1:]
    names = [line.strip().split(" (compatibility version")[0] for line in lines]
    return names[1:] if path.suffix == ".dylib" else names


def rpaths(path):
    return re.findall(r"cmd LC_RPATH\s+cmdsize \d+\s+path (.+?) \(offset",
                      output("otool", "-arch", "arm64", "-l", path))


def system(ref):
    return ref.startswith(("/usr/lib/", "/System/Library/"))


def licenses(keg, dest):
    if dest.exists():
        return
    files = [p for p in keg.iterdir() if p.is_file() and
             p.name.upper().startswith(("LICENSE", "LICENCE", "COPYING", "COPYRIGHT", "NOTICE"))]
    if not files:
        raise ValueError(f"Falta licencia en {keg}")
    dest.mkdir(parents=True)
    for p in files:
        shutil.copyfile(p, dest / p.name)


def bundle(pkg, names):
    lib = pkg / "lib"
    lib.mkdir()
    cellar = Path(output("brew", "--cellar")).resolve()
    pending = [(pkg / name, pkg / name) for name in names]
    owners = {}
    versions = {}
    inventory = []
    for source, target in pending:
        paths = rpaths(source)
        edits = []
        if target.parent == lib:
            edits += ["-id", "@rpath/" + target.name]
        for ref in dependencies(source):
            if system(ref):
                continue
            if ref.startswith("@rpath/"):
                dirs = [p.replace("@loader_path", str(source.parent)) for p in paths]
                candidates = [Path(d) / ref[7:] for d in dirs] + [source.parent / ref[7:]]
                dep = next((p for p in candidates if p.is_file()), None)
                if dep is None:
                    raise ValueError(f"{source}: {ref} sin resolver")
            else:
                dep = Path(ref.replace("@loader_path", str(source.parent)))
            real = dep.resolve(strict=True)
            formula, version, *_ = real.relative_to(cellar).parts
            name = real.name
            if name in owners and owners[name] != real:
                raise ValueError(f"Colisión de bibliotecas: {name}")
            if name not in owners:
                owners[name] = real
                licenses(cellar / formula / version, pkg / "licenses" / formula / version)
                shutil.copyfile(real, lib / name)
                pending.append((real, lib / name))
            prefix = "@loader_path/" if target.parent == lib else "@loader_path/lib/"
            edits += ["-change", ref, prefix + name]
        for path in dict.fromkeys(paths):
            edits += ["-delete_rpath", path]
        target.chmod(0o755)
        if edits:
            subprocess.run(["install_name_tool", *edits, target], check=True)
        subprocess.run(["lipo", target, "-verify_arch", "arm64"], check=True)
        subprocess.run(["codesign", "--force", "--sign", "-", target], check=True)
        subprocess.run(["codesign", "--verify", "--strict", target], check=True)
        floor = re.search(r"\bminos ([\d.]+)", output("xcrun", "vtool", "-arch", "arm64",
                                                      "-show-build", target))
        if not floor:
            raise ValueError(f"Sin versión mínima macOS en {target}")
        versions[target.relative_to(pkg)] = floor[1]
        inventory.append(f"{target.relative_to(pkg)}:\n" +
                         "\n".join("  " + ref for ref in dependencies(target)))
        for ref in dependencies(target):
            if not system(ref) and not (ref.startswith("@loader_path/") and
                                        (target.parent / ref[13:]).is_file()):
                raise ValueError(f"Referencia sin relocalizar: {target}: {ref}")
        if rpaths(target):
            raise ValueError(f"LC_RPATH residual: {target}")
    (pkg / "dependencies.txt").write_text("\n".join(inventory) + "\n")
    minimum = max(versions.values(), key=lambda s: tuple(map(int, s.split("."))))
    (pkg / "runtime.txt").write_text(f"macOS ARM64 mínimo declarado: {minimum}\n" +
                                     "".join(f"{p}: {v}\n" for p, v in versions.items()))


if __name__ == "__main__":
    bundle(Path(sys.argv[1]).resolve(), sys.argv[2:])
