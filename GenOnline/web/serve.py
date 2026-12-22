#!/usr/bin/env python3
"""Serves a Generals Online web build on this computer for testing and replays.

The game runs its threads and audio on shared memory, which a browser allows only on a page served with the
cross-origin isolation headers. This server sends them and listens on the loopback address only. It also fetches
replays from the Generals Online match data storage and community patch releases from GitHub for the page, because both
send no cross-origin headers.
"""

import argparse
import functools
import http.server
import os
import re
import sys
import urllib.error
import urllib.parse
import urllib.request

REPLAY_PATH = '/replay'
REPLAY_HOSTS = {'genonline-matchdata-live.s3.de.io.cloud.ovh.net'}
REPLAY_LIMIT = 64 * 1024 * 1024
PATCH_PATH = '/patch'
PATCH_RELEASES = 'https://github.com/TheSuperHackers/GeneralsGamePatch2/releases/download'
PATCH_FILES = 'https://release-assets.githubusercontent.com/'
PATCH_NAME = re.compile(r'\w[\w.-]*', re.ASCII)
PATCH_LIMIT = 256 * 1024 * 1024


class NoRedirect(urllib.request.HTTPRedirectHandler):
    # A redirect could lead outside the replay storage, so it fails like any other error.
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return None


class PatchRedirect(urllib.request.HTTPRedirectHandler):
    # GitHub sends a release download on to its file storage, and any other target fails.
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        if not newurl.startswith(PATCH_FILES):
            return None
        return super().redirect_request(req, fp, code, msg, headers, newurl)


replay_opener = urllib.request.build_opener(NoRedirect)
patch_opener = urllib.request.build_opener(PatchRedirect)


class IsolatedHandler(http.server.SimpleHTTPRequestHandler):
    extensions_map = {
        **http.server.SimpleHTTPRequestHandler.extensions_map,
        '.js': 'text/javascript',
        '.wasm': 'application/wasm',
    }

    allowed_hosts = set()

    # A page on another site can point its own host name at 127.0.0.1, so only requests for this computer are served.
    def parse_request(self):
        if not super().parse_request():
            return False
        if self.headers.get('Host', '').lower() not in self.allowed_hosts:
            self.send_error(403, 'Only localhost may load this page')
            return False
        return True

    def do_GET(self):
        url = urllib.parse.urlsplit(self.path)
        if url.path == REPLAY_PATH:
            self.send_replay(urllib.parse.parse_qs(url.query).get('url', [''])[0])
        elif url.path == PATCH_PATH:
            query = urllib.parse.parse_qs(url.query)
            self.send_patch(query.get('tag', [''])[0], query.get('name', [''])[0])
        else:
            super().do_GET()

    def send_replay(self, address):
        source = urllib.parse.urlsplit(address)
        if source.scheme != 'https' or source.hostname not in REPLAY_HOSTS or source.port is not None:
            self.send_error(403, 'Replays load only from the Generals Online match data storage')
            return
        self.relay(replay_opener, address, REPLAY_LIMIT, 'The match data storage')

    def send_patch(self, tag, name):
        if not PATCH_NAME.fullmatch(tag) or not PATCH_NAME.fullmatch(name) or not name.endswith('.zip'):
            self.send_error(400, 'The community patch release is not valid')
            return
        self.relay(patch_opener, f'{PATCH_RELEASES}/{tag}/{name}', PATCH_LIMIT, 'GitHub')

    def relay(self, opener, address, limit, source):
        try:
            with opener.open(address, timeout=30) as response:
                data = response.read(limit + 1)
        except urllib.error.HTTPError as error:
            self.send_error(502, f'{source} answered {error.code}')
            return
        except (urllib.error.URLError, OSError) as error:
            self.send_error(502, f'{source} did not answer: {error}')
            return
        if len(data) > limit:
            self.send_error(502, f'The file from {source} is larger than {limit // (1024 * 1024)} MiB')
            return
        self.send_response(200)
        self.send_header('Content-Type', 'application/octet-stream')
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def end_headers(self):
        self.send_header('Cross-Origin-Opener-Policy', 'same-origin')
        self.send_header('Cross-Origin-Embedder-Policy', 'require-corp')
        # A rebuilt game must not run against a cached script of the previous build.
        self.send_header('Cache-Control', 'no-store')
        super().end_headers()


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('folder', nargs='?', default=here,
                        help='folder with index.html and genonline_zerohour.js, by default the folder of this script')
    parser.add_argument('--port', type=int, default=8000, help='port to listen on, 8000 by default')
    args = parser.parse_args()

    folder = os.path.abspath(args.folder)
    if not os.path.isfile(os.path.join(folder, 'genonline_zerohour.js')):
        sys.exit(f'{folder} has no genonline_zerohour.js. Pass the folder of a web build.')

    IsolatedHandler.allowed_hosts = {f'localhost:{args.port}', f'127.0.0.1:{args.port}'}
    handler = functools.partial(IsolatedHandler, directory=folder)
    with http.server.ThreadingHTTPServer(('127.0.0.1', args.port), handler) as server:
        print(f'Serving {folder} at http://localhost:{args.port}/ (Ctrl+C stops it)')
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == '__main__':
    main()
