from argparse import ArgumentParser
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Timer
import webbrowser

parser = ArgumentParser(description='Lancer Rupture Bourgogne–Franche-Comté sur ce PC')
parser.add_argument('--port', type=int, default=8767)
parser.add_argument('--root', type=Path, default=Path(__file__).resolve().parent)
parser.add_argument('--open', action='store_true')
options = parser.parse_args()
handler = partial(SimpleHTTPRequestHandler, directory=str(options.root))
with ThreadingHTTPServer(('127.0.0.1', options.port), handler) as server:
    url = f'http://127.0.0.1:{server.server_port}/'
    print(f'Rupture Bourgogne–Franche-Comté · {url}', flush=True)
    if options.open:
        Timer(.3, webbrowser.open, args=(url,)).start()
    server.serve_forever()
