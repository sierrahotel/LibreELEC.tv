#!/usr/bin/env python3
"""Run the production CDM status tracker, key callback and video decode body."""
import argparse
from pathlib import Path
import subprocess
import tempfile

def block(text, signature):
    start=text.index(signature); pos=text.index('{',start);depth=1;end=pos+1
    while depth:
        if text[end]=='{': depth+=1
        elif text[end]=='}': depth-=1
        end+=1
    return text[start:end]

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--source',type=Path,required=True)
p.add_argument('--sanitize',action='store_true')
p.add_argument('--compare-ref',help='Verify the earlier decode path lacks notification')
a=p.parse_args();s=a.source.resolve()
source=(s/'src/decrypters/widevine/WVCencSingleSampleDecrypter.cpp').read_text()
fixture=Path(__file__).with_name('test-key-failure.cpp').read_text()
fixture=fixture.replace('// PRODUCTION_CALLBACK',block(source,'void CWVCencSingleSampleDecrypter::AddSessionKey('))
# Control monotonic time without waiting; production uses steady_clock::now().
fixture=fixture.replace('// PRODUCTION_DECODE',block(source,'VIDEOCODEC_RETVAL CWVCencSingleSampleDecrypter::DecryptAndDecodeVideo(').replace('DRM::KeyFailure::Clock::now()','testNow'))
with tempfile.TemporaryDirectory(prefix='isa-key-failure-') as temp:
    cpp=Path(temp)/'test.cpp';cpp.write_text(fixture);exe=Path(temp)/'test'
    cmd=['g++','-std=c++17','-pthread','-Wall','-Wextra','-Wno-unused-parameter','-I'+str(s/'src'),'-I'+str(s/'lib/cdm'),str(cpp),'-o',str(exe)]
    if a.sanitize:cmd+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-g']
    subprocess.run(cmd,check=True);subprocess.run([str(exe)],check=True,timeout=30)
    if a.compare_ref:
        old=subprocess.check_output(['git','show',a.compare_ref+':src/decrypters/widevine/WVCencSingleSampleDecrypter.cpp'],cwd=s,text=True)
        control=fixture
        for signature in ['void CWVCencSingleSampleDecrypter::AddSessionKey(', 'VIDEOCODEC_RETVAL CWVCencSingleSampleDecrypter::DecryptAndDecodeVideo(']:
            current=block(source,signature).replace('DRM::KeyFailure::Clock::now()','testNow')
            control=control.replace(current,block(old,signature))
        cpp.write_text(control);subprocess.run(cmd,check=True)
        result=subprocess.run([str(exe)],capture_output=True,text=True,timeout=30)
        if result.returncode==0 or 'persistent CDM failure notification' not in result.stderr:
            raise RuntimeError('Original path did not reproduce missing notification: '+result.stderr)
        print('Original .17 decode path fails persistent CDM failure notification check, as expected')
