"""Sirve el artefacto local y permite abrir rutas de React directamente."""
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import argparse


class Handler(SimpleHTTPRequestHandler):
    def do_GET(self):
        if 'text/html' in self.headers.get('Accept', '') and not Path(self.translate_path(self.path)).exists():
            self.path = '/index.html'
        super().do_GET()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', type=int, default=5173)
    args = parser.parse_args()
    handler = partial(Handler, directory=str(Path(__file__).resolve().parent))
    with ThreadingHTTPServer(('127.0.0.1', args.port), handler) as server:
        print(f'http://localhost:{server.server_port}', flush=True)
        server.serve_forever()
