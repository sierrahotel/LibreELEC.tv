#!/usr/bin/env python3
"""Run production updater and DASH snapshot/fetch/apply/merge with controlled I/O/parser."""
import argparse,pathlib,subprocess,tempfile,shlex
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--source',required=True,type=pathlib.Path)
p.add_argument('--kodi-include',required=True,type=pathlib.Path)
p.add_argument('--bento-include',required=True,type=pathlib.Path)
p.add_argument('--sanitize',action='store_true');a=p.parse_args();s=a.source.resolve()
dash=(s/'src/parser/DASHTree.cpp').read_text();start=dash.index('struct adaptive::CDashTree::UpdateRequest');end=dash.index('bool adaptive::CDashTree::InsertLiveSegment',start)
fixture=pathlib.Path(__file__).with_name('test-manifest-lock.cpp').read_text().replace('// PRODUCTION_DASH_PHASES',dash[start:end])
with tempfile.TemporaryDirectory(prefix='isa-manifest-lock-') as directory:
 test=pathlib.Path(directory)/'test.cpp';test.write_text(fixture);exe=test.with_suffix('')
 command=['g++','-std=c++17','-DINPUTSTREAM_TEST_BUILD','-pthread','-ffunction-sections','-fdata-sections','-Wl,--gc-sections','-I'+str(s/'src'),'-I'+str(a.kodi_include.resolve()),'-I'+str(a.bento_include.resolve())]
 if a.sanitize:command+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-g']
 names=['AdaptiveTree.cpp','Segment.cpp','Period.cpp','Representation.cpp','AdaptationSet.cpp','CommonSegAttribs.cpp','CommonAttribs.cpp','SegTemplate.cpp']
 command += [str(s/'src/common'/name) for name in names]
 command += [str(s/'src/utils'/name) for name in ['UrlUtils.cpp','StringUtils.cpp','LoopbackTransfer.cpp']]
 command += [str(test),'-o',str(exe)]+shlex.split(subprocess.check_output(['pkg-config','--cflags','--libs','libcurl'],text=True))
 subprocess.run(command,check=True);subprocess.run([str(exe)],check=True,timeout=30)
