#!/usr/bin/env python3
"""Compile production startup window/pipe and local transport; run regressions."""
import argparse
import collections
import http.server
import pathlib
import shlex
import subprocess
import tempfile
import threading

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--source', required=True, type=pathlib.Path)
p.add_argument('--sanitize', action='store_true')
a = p.parse_args()
source = a.source.resolve()
barrier = threading.Barrier(2)
counts = collections.Counter()
count_lock = threading.Lock()
shutdown = threading.Event()

class Origin(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        with count_lock:
            counts[self.path] += 1
        if self.path == '/stall':
            self.send_response(200)
            self.send_header('Content-Length', '1')
            self.end_headers()
            self.wfile.flush()
            shutdown.wait(10)
            return
        if self.path not in {'/parallel/a', '/parallel/b'}:
            self.send_error(404)
            return
        if self.headers.get('X-Test') != 'original-owner':
            self.send_error(403)
            return
        try:
            barrier.wait(timeout=4)
        except threading.BrokenBarrierError:
            self.send_error(504)
            return
        body = ('original-' + self.path[-1]).encode()
        self.send_response(200)
        self.send_header('Cache-Control', 'max-age=1')
        self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        self.wfile.write(body)
    def log_message(self, *args):
        pass

server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Origin)
server.daemon_threads = True
thread = threading.Thread(target=server.serve_forever, daemon=True)
thread.start()
try:
    with tempfile.TemporaryDirectory(prefix='isa-startup-download-') as directory:
        executable = str(pathlib.Path(directory)/'test-startup-download')
        command = ['g++', '-std=c++17', '-pthread', '-Wall', '-Wextra', '-I'+str(source/'src')]
        if a.sanitize:
            command += ['-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-g']
        command += [str(pathlib.Path(__file__).with_name('test-startup-download.cpp')),
                    str(source/'src/utils/LoopbackTransfer.cpp'), '-o', executable]
        command += shlex.split(subprocess.check_output(['pkg-config', '--cflags', '--libs', 'libcurl'], text=True))
        subprocess.run(command, check=True)
        subprocess.run([executable, 'http://127.0.0.1:'+str(server.server_port)], check=True)
        assert counts == {'/parallel/a': 1, '/parallel/b': 1, '/stall': 1}, counts
        print('Origin counts verified: one request per intended consumer; no re-fetch')
finally:
    shutdown.set()
    server.shutdown()
    server.server_close()
    thread.join()
