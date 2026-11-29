#!/usr/bin/env python3
"""Compare five catalog indexes on a fresh mongod through the actual metadata API."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack
import hashlib
import json
import os
from pathlib import Path
import secrets
import subprocess
import tempfile
import time
from urllib.error import HTTPError
from urllib.request import urlopen

from tecflix_v2_load_probe import summarize
from tecflix_v2_mongo_replica_lab import available_ports, status, stop, wait_for

ROOT = Path(__file__).resolve().parents[1]
QUERIES = {"public_date_id": "sort=uploaded_at", "public_title_id": "sort=title",
           "public_author_id": "sort=author", "tag_date_id": "tag=class&sort=uploaded_at",
           "tag_title_id": "tag=class&sort=title"}
SEED = """
for (let batch=0; batch<24; ++batch) {
  const rows=[];
  for (let j=0; j<1000; ++j) {
    const i=batch*1000+j, date=new Date(1600000000000+i*1000).toISOString().replace('.000','');
    rows.push({_id:'clip-'+i, owner_id:String(i%137), owner_name:'Autor '+(i%137),
      title:'Título '+(i%991), description:'fixture', tags:[i%4===0?'class':'other'],
      visibility:i%3===0?'private':'public', uploaded_at:date, updated_at:date, topic:'lab',
      size_bytes:32, duration_seconds:3, genres:[], cast:[]});
  }
  db.videos.insertMany(rows);
}
"""


def sample(url, expected):
    start = time.perf_counter()
    code = None
    try:
        with urlopen(url, timeout=5) as res:
            body = res.read()
            code = res.status
            if hashlib.sha256(body).digest() != expected:
                raise ValueError("El catálogo cambió de orden o de contenido")
    except HTTPError as error:
        code = error.code
        error.close()
    except OSError:
        pass
    return code, "metadata", (time.perf_counter() - start) * 1000


def run(binary, output):
    mongo_port, http_port = available_ports(2)
    base = f"http://127.0.0.1:{http_port}"
    uri = f"mongodb://127.0.0.1:{mongo_port}/catalog_lab?serverSelectionTimeoutMS=1500"
    indexes = json.loads((ROOT / "infraestructure/mongo-v2/catalog-indexes.json").read_text())
    rows = []
    with tempfile.TemporaryDirectory(prefix="tecflix-catalog-") as folder, ExitStack() as stack:
        def launch(command, **env):
            process = subprocess.Popen(command, cwd=folder, env={**os.environ, **env},
                                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            stack.callback(stop, process)
            return process

        db = launch(["mongod", "--dbpath", folder, "--bind_ip", "127.0.0.1", "--port", str(mongo_port),
                     "--nounixsocket", "--wiredTigerCacheSizeGB", "0.25"])

        def shell(expr):
            if db.poll() is not None:
                raise RuntimeError("Terminó el motor de laboratorio")
            subprocess.run(["mongosh", "--quiet", "--norc", uri, "--eval", expr], check=True,
                           stdout=subprocess.DEVNULL, timeout=40)

        wait_for("mongod propio", lambda: (Path(folder) / "WiredTiger.wt").exists())
        shell(SEED)
        api = launch([binary], MONGO_URI=uri, MONGO_DB="catalog_lab", AUTH_SECRET=secrets.token_hex(32),
                     PORT=str(http_port))
        wait_for("metadata", lambda: api.poll() is None and status(base) == 200)

        for index in indexes:
            name = index["name"]
            url = base + "/api/metadata/videos?page_size=10&" + QUERIES[name]
            with urlopen(url, timeout=5) as resp:
                body = resp.read()
                page = json.loads(body)
                if len(page["items"]) != 10 or page["total"] != (4000 if name.startswith("tag") else 16000):
                    raise RuntimeError("Fixture o filtro inesperado")
                expected = hashlib.sha256(body).digest()
            active = False
            for rep in range(1, 4):
                for after in ([False, True] if rep % 2 else [True, False]):
                    if after != active:
                        if after:
                            shell("db.videos.createIndex(" + json.dumps(index["key"]) + "," +
                                  json.dumps({k: v for k, v in index.items() if k != "key"}) + ")")
                        else:
                            shell("db.videos.dropIndex(" + json.dumps(name) + ")")
                        active = after
                    with ThreadPoolExecutor(max_workers=4) as pool:
                        warm = list(pool.map(lambda _: sample(url, expected), range(12)))
                        if any(code != 200 for code, _, _ in warm):
                            raise RuntimeError("Falló el calentamiento")
                        start = time.perf_counter()
                        def worker(_):
                            results = []
                            while time.perf_counter() - start < 1.5:
                                results.append(sample(url, expected))
                            return results
                        results = [r for group in pool.map(worker, range(4)) for r in group]
                        elapsed = time.perf_counter() - start
                    row = dict(index=name, after=after, repetition=rep, seconds=round(elapsed, 4),
                               **summarize(results, elapsed))
                    rows.append(row)
                    print(name, rep, after, row["successful_requests_per_second"], flush=True)
                    if row["successful_requests"] != len(results):
                        raise RuntimeError("Error HTTP o de transporte")
            if active:
                shell("db.videos.dropIndex(" + json.dumps(name) + ")")
    output.write_text(json.dumps(rows, indent=2) + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("metadata", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    run(args.metadata.resolve(), args.output)
