#!/usr/bin/env python3
"""Exercise the actual selection transaction and shared wire sender with stream doubles."""
import argparse,pathlib,subprocess,tempfile
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source',required=True,type=pathlib.Path);p.add_argument('--sanitize',action='store_true');a=p.parse_args()
s=a.source.resolve();text=(s/'src/Session.cpp').read_text();start=text.index('bool CSession::PlanInitialization(');end=text.index('void CSession::PrepareStream(',start);method=text[start:end]
fixture=pathlib.Path(__file__).with_name('test-playback-init.cpp').read_text().replace('// PRODUCTION_METHOD',method)
with tempfile.TemporaryDirectory(prefix='isa-playback-init-') as directory:
 f=pathlib.Path(directory)/'test.cpp';f.write_text(fixture);exe=f.with_suffix('')
 cmd=['g++','-std=c++17','-Wall','-Wextra','-I'+str(s/'src'),str(f),'-o',str(exe)]
 if a.sanitize:cmd+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-g']
 subprocess.run(cmd,check=True);subprocess.run([str(exe)],check=True,timeout=20)
