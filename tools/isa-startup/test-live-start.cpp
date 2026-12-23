// SPDX-License-Identifier: GPL-2.0-or-later
#include "common/LiveStart.h"
#include "common/Period.h"
#include <cmath>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace PLAYLIST;
static void Check(bool value) { if (!value) throw std::runtime_error("assertion failed"); }
static CSegContainer Timeline(const std::vector<uint64_t>& bounds)
{
  CSegContainer timeline;
  for (size_t i = 1; i < bounds.size(); ++i)
  {
    CSegment segment;
    segment.startPTS_ = bounds[i - 1]; segment.m_endPts = bounds[i]; segment.m_number = i;
    timeline.Add(segment);
  }
  return timeline;
}
static CSegContainer Uniform(uint64_t start, uint64_t duration, size_t count)
{
  std::vector<uint64_t> bounds;
  for (size_t i = 0; i <= count; ++i) bounds.push_back(start + duration * i);
  return Timeline(bounds);
}

int main()
{
  size_t passed = 0, failed = 0;
  auto run = [&](const char* name, const std::function<void()>& test)
  {
    try { test(); ++passed; std::cout << "PASS " << name << '\n'; }
    catch (const std::exception&) { ++failed; std::cerr << "FAIL " << name << '\n'; }
  };
  run("constant duration preserves intended live delay", []
  {
    auto t = Uniform(0, 4000, 20); LiveTimeline v{t,1000,0};
    Check(MakeLiveStartAnchor(v,16) == 64); Check(FindLiveStart(v,64) == 16);
  });
  run("AAC duration rounding cannot move audio one segment ahead", []
  {
    auto video = Uniform(0,40000,20);
    std::vector<uint64_t> audioBounds;
    for (size_t i=0;i<=20;++i) audioBounds.push_back(i*192000+(i%2?256:768));
    auto audio = Timeline(audioBounds);
    auto anchor = MakeLiveStartAnchor({video,10000,0},16);
    Check(anchor == 64);
    const auto pos = FindLiveStart({audio,48000,0},*anchor,0.050L);
    Check(pos == 16);
    // The old integer delay is 3 audio segments versus 4 video segments.
    const auto* last = audio.GetBack();
    Check((16*48000)/(last->m_endPts-last->startPTS_) == 3);
  });
  run("audio just after video boundary avoids whole-segment preroll", []
  {
    auto audio=Uniform(53333,40000000,20);
    Check(FindLiveStart({audio,10000000,0},64,0.050L)==16);
  });
  run("audio before video boundary selects its covering interval", []
  {
    auto audio=Uniform(0,40000000,20);
    Check(FindLiveStart({audio,10000000,-0.005L},64,0.050L)==16);
  });
  run("boundary tolerance does not permit a full-segment jump", []
  {
    auto audio=Uniform(51000,4000000,20);
    Check(FindLiveStart({audio,1000000,0},64,0.050L)==15);
  });
  run("variable durations select by time rather than final duration", []
  {
    auto t=Timeline({0,3,8,10,17,20,24,31,40});
    Check(MakeLiveStartAnchor({t,1,0},16)==24);
  });
  run("different timescales map to the same presentation interval", []
  {
    auto v=Uniform(0,360000,20),a=Uniform(0,192000,20);
    auto anchor=MakeLiveStartAnchor({v,90000,0},16);
    Check(FindLiveStart({a,48000,0},*anchor)==16);
  });
  run("presentation offsets and nonzero period start are normalized", []
  {
    auto v=Uniform(9000000,360000,20),a=Uniform(48000000,192000,20);
    // Video PTO 100s; audio PTO 1000s; period begins at 120s.
    auto anchor=MakeLiveStartAnchor({v,90000,120-100},16);
    Check(anchor==184);
    Check(FindLiveStart({a,48000,120-1000},*anchor)==16);
  });
  run("large timestamp origins retain fractional boundary precision", []
  {
    auto v=Uniform(24103139798186ULL,40000000,20);
    auto a=Uniform(24103139851520ULL,40000000,20);
    auto anchor=MakeLiveStartAnchor({v,10000000,0},16);
    Check(FindLiveStart({a,10000000,0},*anchor,0.050L)==16);
  });
  run("manifest window advances without changing a frozen anchor", []
  {
    auto v=Uniform(0,4000,20),advanced=Uniform(4000,4000,20);
    auto anchor=MakeLiveStartAnchor({v,1000,0},16);
    Check(FindLiveStart({advanced,1000,0},*anchor)==15);
    Check(*anchor==64);
  });
  run("unavailable old anchor clamps to first retained interval", []
  {
    auto t=Uniform(100000,4000,5); Check(FindLiveStart({t,1000,0},64)==0);
  });
  run("short manifest clamps excessive delay without skipping first", []
  {
    auto t=Uniform(0,4000,2);auto anchor=MakeLiveStartAnchor({t,1000,0},16);
    Check(anchor==0); Check(FindLiveStart({t,1000,0},*anchor)==0);
  });
  run("real container GetNext consumes selected target, not its successor", []
  {
    auto t=Uniform(0,4000,20); LiveTimeline track{t,1000,0};
    for(size_t pos:{size_t(0),size_t(1),size_t(16),size_t(19)})
      Check(t.GetNext(LiveStartPredecessor(track,pos))==t.Get(pos));
  });
  run("timeline gaps select the next available interval", []
  {
    auto t=Uniform(0,4,1);auto next=Uniform(8,4,1);t.Add(*next.Get(0));
    Check(FindLiveStart({t,1,0},6)==1);
  });
  run("future anchor clamps to the final complete interval", []
  {
    auto t=Uniform(0,4,3); Check(FindLiveStart({t,1,0},100)==2);
  });
  run("empty timelines do not create an anchor", []
  {
    CSegContainer t;Check(!MakeLiveStartAnchor({t,1,0},16));Check(!FindLiveStart({t,1,0},1));
  });
  run("zero timescale fails without division", []
  {
    auto t=Uniform(0,4,3);Check(!MakeLiveStartAnchor({t,0,0},16));Check(!FindLiveStart({t,0,0},1));
  });
  run("invalid, missing and initialization intervals are skipped", []
  {
    CSegContainer t;CSegment x;t.Add(x);x.startPTS_=0;x.m_endPts=0;t.Add(x);
    x.m_endPts=4;x.SetIsInitialization(true);t.Add(x);
    Check(!MakeLiveStartAnchor({t,1,0},16));
    x.SetIsInitialization(false);t.Add(x);Check(FindLiveStart({t,1,0},1)==3);
  });
  run("period anchor storage is independent", []
  {
    CPeriod first,second;first.m_liveStartAnchor=64;Check(!second.m_liveStartAnchor);
  });
  std::cout<<passed<<'/'<<passed+failed<<" passed\n";
  return failed?1:0;
}
