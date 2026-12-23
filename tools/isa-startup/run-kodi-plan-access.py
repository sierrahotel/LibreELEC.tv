#!/usr/bin/env python3
"""Compile the exact Kodi demux class and reproduce VideoPlayer's public calls.

Unrelated FFmpeg/stream types are declaration doubles. The complete production
CDVDDemux class, including its access sections, is used without modifications.
"""
import argparse
import pathlib
import subprocess
import tempfile
p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--source', required=True, type=pathlib.Path)
p.add_argument('--compare-ref', help='Git ref expected to reproduce protected-access failure')
a = p.parse_args()
source = a.source.resolve()
header = 'xbmc/cores/VideoPlayer/DVDDemuxers/DVDDemux.h'
prelude = '''#include <cstdint>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>
struct CDemuxStream {}; struct DemuxPacket {}; struct ProgramInfo {};
enum StreamType { STREAM_NONE };
'''
fixture = '''
class TestDemux : public CDVDDemux {
public:
  int calls = 0;
  bool Reset() override { return true; }
  void Flush() override {}
  DemuxPacket* Read() override { return nullptr; }
  bool SeekTime(double, bool, double*) override { return false; }
  std::vector<CDemuxStream*> GetStreams() const override { return {}; }
  int GetNrOfStreams() const override { return 0; }
  void PlanStreams(int, int) override { ++calls; }
protected:
  CDemuxStream* GetStream(int) const override { return nullptr; }
};
int main() {
  TestDemux implementation;
  CDVDDemux* demux = &implementation; // Same static type as VideoPlayer.
  demux->PlanStreams(-1, -1);
  demux->PlanStreams(1001, 1002);
  demux->PlanStreams(-1, -1);
  return implementation.calls == 3 ? 0 : 1;
}
'''
with tempfile.TemporaryDirectory(prefix='kodi-plan-access-') as directory:
    test = pathlib.Path(directory)/'test.cpp'
    executable = test.with_suffix('')
    def build(text):
        actual_class = text[text.index('class CDVDDemux\n'):]
        test.write_text(prelude + actual_class + fixture)
        return subprocess.run(['g++', '-std=c++17', str(test), '-o', str(executable)],
                              text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if a.compare_ref:
        old = subprocess.check_output(['git', 'show', a.compare_ref+':'+header], cwd=source, text=True)
        result = build(old)
        if result.returncode == 0 or 'protected within this context' not in result.stdout:
            raise SystemExit('Baseline must fail with the observed protected-access error: '+result.stdout)
        print('PASS original patch reproduces protected-access build failure')
    result = build((source/header).read_text())
    if result.returncode:
        raise SystemExit(result.stdout)
    subprocess.run([str(executable)], check=True)
    print('PASS corrected production class compiles and dispatches all three public calls')
