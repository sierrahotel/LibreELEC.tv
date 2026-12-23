#!/usr/bin/env python3
"""Run actual AdaptiveStream priming/worker tests with controlled HTTP delivery."""
import argparse
import pathlib
import subprocess
import tempfile
import shlex
p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--source', required=True, type=pathlib.Path)
p.add_argument('--kodi-include', required=True, type=pathlib.Path)
p.add_argument('--bento-include', required=True, type=pathlib.Path,
               help='directory containing bento4/Ap4.h')
p.add_argument('--sanitize', action='store_true')
a = p.parse_args()
source = a.source.resolve()
with tempfile.TemporaryDirectory(prefix='isa-first-media-') as directory:
    executable = str(pathlib.Path(directory)/'test-first-media')
    command = ['g++', '-std=c++17', '-DINPUTSTREAM_TEST_BUILD', '-pthread',
               '-ffunction-sections', '-fdata-sections', '-Wl,--gc-sections',
               '-I'+str(source/'src'), '-I'+str(a.kodi_include.resolve()),
               '-I'+str(a.bento_include.resolve())]
    if a.sanitize:
        command += ['-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-g']
    names = ['common/AdaptiveStream.cpp', 'common/AdaptiveTree.cpp',
             'common/Segment.cpp', 'common/Period.cpp', 'common/Representation.cpp',
             'common/AdaptationSet.cpp', 'common/CommonSegAttribs.cpp',
             'common/CommonAttribs.cpp', 'common/SegTemplate.cpp',
             'utils/UrlUtils.cpp', 'utils/StringUtils.cpp', 'utils/LoopbackTransfer.cpp']
    command += [str(source/'src'/name) for name in names]
    command += [str(pathlib.Path(__file__).with_name('test-first-media.cpp')), '-o', executable]
    command += shlex.split(subprocess.check_output(['pkg-config', '--cflags', '--libs', 'libcurl'], text=True))
    subprocess.run(command, check=True)
    subprocess.run([executable], check=True, timeout=30)
