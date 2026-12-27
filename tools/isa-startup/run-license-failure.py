#!/usr/bin/env python3
"""Run production diagnostic, initialisation and factory code with HTTP/CDM/Kodi doubles."""
import argparse
from pathlib import Path
import subprocess
import tempfile
import xml.etree.ElementTree as ET


def block(text, signature):
    start = text.index(signature)
    # Factory and constructor bodies contain no braces in string literals.
    brace = text.index('{', start)
    depth, pos = 1, brace + 1
    while depth:
        if text[pos] == '{': depth += 1
        elif text[pos] == '}': depth -= 1
        pos += 1
    return text[start:pos]


p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--source', required=True, type=Path)
p.add_argument('--rapidjson-include', required=True, type=Path)
p.add_argument('--sanitize', action='store_true')
p.add_argument('--compare-ref', help='Demonstrate rejection of the original initial-HTTP-failure path')
a = p.parse_args()
source = a.source.resolve()
settings = ET.parse(source/'inputstream.adaptive/resources/settings.xml.in')
assert settings.find(".//setting[@id='debug.license.trace']/default").text == 'false', 'Sensitive trace must default off'
decrypter = (source/'src/decrypters/widevine/WVCencSingleSampleDecrypter.cpp').read_text()
factory = (source/'src/decrypters/widevine/WVDecrypter.cpp').read_text()
fixture = Path(__file__).with_name('test-license-failure.cpp').read_text()
parts = {
    '// PRODUCTION_REPORT': block(decrypter, 'void ReportLicenseHttpFailure('),
    '// PRODUCTION_CAPTURE': block(decrypter, 'void CaptureLicenseHttpFailure('),
    '// PRODUCTION_CONSTRUCTOR': block(decrypter, 'CWVCencSingleSampleDecrypter::CWVCencSingleSampleDecrypter('),
    '// PRODUCTION_HTTP_FAILURE': block(decrypter, 'if (statusCode == -1 || statusCode >= 400)'),
    '// PRODUCTION_FACTORY': block(factory, 'Adaptive_CencSingleSampleDecrypter* CWVDecrypter::CreateSingleSampleDecrypter('),
}
for marker, body in parts.items():
    fixture = fixture.replace(marker, body)
with tempfile.TemporaryDirectory(prefix='isa-license-failure-') as temp:
    cpp = Path(temp)/'test.cpp'; cpp.write_text(fixture)
    exe = Path(temp)/'test'
    cmd = ['g++', '-std=c++17', '-pthread', '-Wall', '-Wextra', '-Wno-unused-parameter',
           '-I'+str(source/'src'), '-isystem', str(a.rapidjson_include.resolve()), str(cpp), '-o', str(exe)]
    if a.sanitize:
        cmd += ['-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-g']
    subprocess.run(cmd, check=True)
    subprocess.run([str(exe)], check=True, timeout=30)
    if a.compare_ref:
        def previous(path):
            return subprocess.check_output(['git', 'show', a.compare_ref+':'+path], cwd=source, text=True)
        old = previous('src/decrypters/widevine/WVCencSingleSampleDecrypter.cpp')
        old_factory = previous('src/decrypters/widevine/WVDecrypter.cpp')
        control = fixture.replace(parts['// PRODUCTION_CONSTRUCTOR'], block(old, 'CWVCencSingleSampleDecrypter::CWVCencSingleSampleDecrypter('))
        control = control.replace(parts['// PRODUCTION_HTTP_FAILURE'], block(old, 'if (statusCode == -1 || statusCode >= 400)'))
        control = control.replace(parts['// PRODUCTION_FACTORY'], block(old_factory, 'Adaptive_CencSingleSampleDecrypter* CWVDecrypter::CreateSingleSampleDecrypter('))
        old_cpp, old_exe = Path(temp)/'original.cpp', Path(temp)/'original'
        old_cpp.write_text(control)
        subprocess.run([str(old_cpp) if v == str(cpp) else str(old_exe) if v == str(exe) else v for v in cmd], check=True)
        result = subprocess.run([str(old_exe)], capture_output=True, text=True, timeout=30)
        if result.returncode == 0 or 'initial_http_rejection' not in result.stderr:
            raise RuntimeError('Original code did not reproduce the expected initial HTTP rejection bug: '+result.stderr)
        print('Original initial-HTTP path fails the first rejection check, as expected')
