#!/usr/bin/env python3
"""Compile and run the production initialization cache/replay regressions."""
import argparse
import pathlib
import subprocess
import tempfile

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--source', required=True, type=pathlib.Path)
p.add_argument('--sanitize', action='store_true')
a = p.parse_args()
with tempfile.TemporaryDirectory(prefix='isa-init-reuse-') as directory:
    executable = str(pathlib.Path(directory)/'test-init-reuse')
    command = ['g++', '-std=c++17', '-pthread', '-Wall', '-Wextra',
               '-I'+str(a.source.resolve()/'src')]
    if a.sanitize:
        command += ['-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-g']
    command += [str(pathlib.Path(__file__).with_name('test-init-reuse.cpp')), '-o', executable]
    subprocess.run(command, check=True)
    subprocess.run([executable], check=True)
