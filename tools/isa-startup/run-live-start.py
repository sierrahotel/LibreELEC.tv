#!/usr/bin/env python3
"""Build timestamp-anchor regressions against real ISA timeline/period code."""
import argparse
import pathlib
import subprocess
import tempfile

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--source', required=True, type=pathlib.Path)
p.add_argument('--kodi-include', required=True, type=pathlib.Path)
p.add_argument('--sanitize', action='store_true')
a = p.parse_args()
source = a.source.resolve()
with tempfile.TemporaryDirectory(prefix='isa-live-start-') as directory:
    executable = str(pathlib.Path(directory) / 'test-live-start')
    command = ['g++', '-std=c++17', '-DINPUTSTREAM_TEST_BUILD', '-ffunction-sections',
               '-fdata-sections', '-Wl,--gc-sections', '-pthread', '-Wall', '-Wextra',
               '-Wno-unused-parameter', '-Wno-ignored-qualifiers', '-I'+str(source/'src'),
               '-I'+str(a.kodi_include.resolve())]
    if a.sanitize:
        command += ['-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-g']
    command += [str(source/'src/common'/name) for name in
                ['Segment.cpp', 'Period.cpp', 'CommonSegAttribs.cpp', 'CommonAttribs.cpp']]
    command += [str(pathlib.Path(__file__).with_name('test-live-start.cpp')), '-o', executable]
    subprocess.run(command, check=True)
    subprocess.run([executable], check=True)
