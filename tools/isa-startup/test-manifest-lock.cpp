// SPDX-License-Identifier: GPL-2.0-or-later
// Exercise the production AdaptiveStream worker/buffer transitions. Only HTTP
// delivery and unrelated settings/filesystem services are test doubles.
#include "common/AdaptiveStream.h"
#include "common/AdaptiveTree.h"
#include "common/Chooser.h"
#include "CompKodiProps.h"
#include "CompResources.h"
#include "CompSettings.h"
#include "SrvBroker.h"
#include "utils/CurlUtils.h"
#include "utils/LoopbackTransfer.h"
#include "utils/FileUtils.h"
#include "utils/Utils.h"
#include <functional>
#include <iostream>
#include <stdexcept>
#include <future>

using namespace adaptive;
using namespace PLAYLIST;
using namespace std::chrono_literals;
static void Check(bool value) { if(!value)throw std::runtime_error("assertion failed"); }
static const std::vector<uint8_t> Init{9,8,7,6};
static const std::vector<uint8_t> Media{1,2,3,4};

// Default settings only. None of the network or service-registry code below is
// used for HTTP: TestStream overrides the existing virtual Download entrypoints.
ADP::KODI_PROPS::CCompKodiProps::CCompKodiProps(const std::map<std::string,std::string>&) {}
CSrvBroker::CSrvBroker() : m_compKodiProps(std::make_unique<ADP::KODI_PROPS::CCompKodiProps>(std::map<std::string,std::string>{})),m_compResources(std::make_unique<ADP::RESOURCES::CCompResources>()),m_compSettings(std::make_unique<ADP::SETTINGS::CCompSettings>()) {}
CSrvBroker::~CSrvBroker() = default;
CHOOSER::IRepresentationChooser::IRepresentationChooser() = default;
// Only the log label is needed; unrelated Bento4 utility routines are not linked.
std::string_view PLAYLIST::StreamTypeToString(StreamType){return "test-track";}
bool ADP::SETTINGS::CCompSettings::IsDebugManifest() const { return false; }
namespace UTILS::FILESYS
{
std::string GetAddonUserPath(){return {};}
std::string PathCombine(std::string_view a,std::string_view b){return std::string(a)+std::string(b);}
bool RemoveDirectory(std::string_view,bool){return true;}
bool CheckDuplicateFilePath(std::string&,uint32_t){return false;}
bool SaveFile(const std::string,const std::string&,bool){return false;}
}
namespace UTILS
{
uint64_t GetTimestamp(){return 0;}
uint64_t GetTimestampMs(){return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
}
namespace UTILS::CURL
{
CUrl::CUrl(std::string_view,const std::atomic<bool>*,const std::atomic<bool>*,const std::string*) {}
CUrl::~CUrl() = default;
int CUrl::Open(bool){throw std::runtime_error("unexpected real transport");}
void CUrl::AddHeaders(const std::map<std::string,std::string>&){}
ReadStatus CUrl::ReadChunk(void*,size_t,size_t&){return ReadStatus::ERROR;}
bool CUrl::IsChunked(){return false;}
bool CUrl::IsEOF(){return false;}
double CUrl::GetDownloadSpeed(){return 0;}
bool DownloadFile(std::string_view,const std::map<std::string,std::string>&,const std::vector<std::string>&,HTTPResponse&,const std::atomic<bool>*){return false;}
}


#include "utils/log.h"
#include "utils/UrlUtils.h"
#include <algorithm>
using namespace UTILS;

struct Control {
  std::mutex mutex;std::condition_variable changed;
  bool entered=false,released=false,fetchDone=false,parseEntered=false,releaseParse=true;
  bool fail=false,bad=false,extraPeriod=false;
  int calls=0,parses=0;std::string url;std::map<std::string,std::string> headers;
  template<class F> void Wait(F pred){std::unique_lock<std::mutex> l(mutex);Check(changed.wait_for(l,2s,pred));}
  void Release(){std::lock_guard<std::mutex> l(mutex);released=true;changed.notify_all();}
};
namespace adaptive {
namespace CURL = UTILS::CURL;
class CDashTree : public AdaptiveTree {
public:
  using AdaptiveTree::m_updateInterval;
  Control& control;
  std::map<std::string,std::string> m_manifestRespHeaders;
  uint32_t m_periodCurrentSeq=10;
  explicit CDashTree(Control& c):control(c){}
  CDashTree(const CDashTree& other):AdaptiveTree(other),control(other.control){}
  TreeType GetTreeType() const override{return TreeType::DASH;}
  CDashTree* Clone() const override{return new CDashTree(*this);}
  bool Open(std::string_view,const std::map<std::string,std::string>&,const std::string& data) override {
    {std::unique_lock<std::mutex> l(control.mutex);++control.parses;control.parseEntered=true;control.changed.notify_all();control.changed.wait(l,[&]{return control.releaseParse;});}
    if(data=="bad")return false;
    Build(20,"p");if(control.extraPeriod)Build(100,"q");location_="https://updated.invalid/live.mpd";m_totalTime=4000;return true;
  }
  void Build(uint64_t start,const char* identity){
    auto p=std::make_unique<CPeriod>();p->SetId(identity);p->SetStart(start);p->SetDuration(4000);
    auto a=std::make_unique<CAdaptationSet>(p.get());a->SetId("a");a->SetStreamType(StreamType::VIDEO);
    auto r=std::make_unique<CRepresentation>(a.get());r->SetId("r");
    for(int i=0;i<3;++i){CSegment seg;seg.startPTS_=start+i*10;seg.m_endPts=seg.startPTS_+10;seg.m_number=seg.startPTS_;r->Timeline().Add(seg);}
    a->GetRepresentations().push_back(std::move(r));p->AddAdaptationSet(a);m_periods.push_back(std::move(p));
  }
  CRepresentation* Rep(){return m_periods[0]->GetAdaptationSets()[0]->GetRepresentations()[0].get();}
  void ConfigureRequest(){manifest_url_="https://old.invalid/live.mpd?old=1";m_manifestUpdParams="token=abc";m_manifestHeaders["X-Test"]="snapshot";m_manifestRespHeaders={{"etag","v1"},{"last-modified","yesterday"}};}
  void ChangeRequest(){manifest_url_="https://different.invalid/new.mpd";m_manifestHeaders["X-Test"]="changed";}
  bool DownloadManifestUpd(std::string_view url,const std::map<std::string,std::string>& headers,const std::vector<std::string>&,CURL::HTTPResponse& response){
    std::unique_lock<std::mutex> l(control.mutex);control.url=url;control.headers=headers;control.entered=true;++control.calls;control.changed.notify_all();
    while(!control.released&&!IsStopping())control.changed.wait_for(l,25ms);
    response.effectiveUrl=url;response.headers={{"etag","v2"}};response.data=control.bad?"bad":"ok";
    control.fetchDone=true;control.changed.notify_all();return !control.fail&&!IsStopping();
  }
  std::unique_ptr<ManifestUpdate> PrepareManifestUpdate() override;
  struct UpdateRequest;
  void OnUpdateSegments() override;
  void MergeManifestUpdate(std::unique_ptr<CDashTree>& updateTree,const std::map<std::string,std::string>& responseHeaders);
  void Start(const std::atomic<bool>& stopped){SetPlaybackStopFlag(stopped);m_updateInterval=3600000;GetTreeUpdMutex().Initialize(this);}
  // Force exactly the first periodic update without sleeps in the test.
  void Trigger(){m_updateInterval=1;GetTreeUpdMutex().ResetStartTime();}
};
}
// PRODUCTION_DASH_PHASES
struct Fixture {
  std::atomic<bool> stopped{false};Control control;CDashTree tree{control};
  Fixture(){tree.ConfigureRequest();tree.Build(10,"p");tree.m_currentPeriod=tree.m_periods[0].get();tree.Rep()->current_segment_=tree.Rep()->Timeline().Get(1);tree.Start(stopped);tree.Trigger();control.Wait([&]{return control.entered;});tree.m_updateInterval=3600000;}
  ~Fixture(){stopped=true;{std::lock_guard<std::mutex> l(control.mutex);control.released=true;control.releaseParse=true;control.changed.notify_all();}tree.GetTreeUpdMutex().Stop();}
  void WaitFetch(){control.Wait([&]{return control.fetchDone;});}
  void WaitParse(){control.Wait([&]{return control.parseEntered;});}
  void Finish(){control.Release();WaitParse();std::lock_guard<AdaptiveTree::TreeUpdateThread> l(tree.GetTreeUpdMutex());}
};
int main(){int pass=0,fail=0;auto run=[&](const char* name,auto f){try{f();++pass;std::cout<<"PASS "<<name<<'\n';}catch(const std::exception& e){++fail;std::cerr<<"FAIL "<<name<<": "<<e.what()<<'\n';}};
run("reader pause proceeds during stalled manifest fetch",[]{Fixture f;auto reader=std::async(std::launch::async,[&]{std::lock_guard<AdaptiveTree::TreeUpdateThread> l(f.tree.GetTreeUpdMutex());return true;});Check(reader.wait_for(200ms)==std::future_status::ready);Check(reader.get());Check(!f.control.fetchDone);});
run("try lock succeeds while HTTP is stalled",[]{Fixture f;Check(f.tree.GetTreeUpdMutex().try_lock());f.tree.GetTreeUpdMutex().unlock();});
run("merge waits for reader pause after fetch completes",[]{Fixture f;f.tree.GetTreeUpdMutex().lock();f.control.Release();f.WaitFetch();{std::unique_lock<std::mutex> l(f.control.mutex);Check(!f.control.changed.wait_for(l,100ms,[&]{return f.control.parseEntered;}));}Check(f.tree.Rep()->Timeline().Get(0)->startPTS_==10);f.tree.GetTreeUpdMutex().unlock();f.WaitParse();});
run("nested pauses all drain before parsing",[]{Fixture f;f.tree.GetTreeUpdMutex().lock();f.tree.GetTreeUpdMutex().lock();f.control.Release();f.WaitFetch();f.tree.GetTreeUpdMutex().unlock();{std::unique_lock<std::mutex> l(f.control.mutex);Check(!f.control.changed.wait_for(l,100ms,[&]{return f.control.parseEntered;}));}f.tree.GetTreeUpdMutex().unlock();f.WaitParse();});
run("reader waits during protected parsing",[]{Fixture f;f.control.releaseParse=false;f.control.Release();f.WaitParse();auto reader=std::async(std::launch::async,[&]{std::lock_guard<AdaptiveTree::TreeUpdateThread> l(f.tree.GetTreeUpdMutex());return true;});Check(reader.wait_for(100ms)==std::future_status::timeout);{std::lock_guard<std::mutex> l(f.control.mutex);f.control.releaseParse=true;f.control.changed.notify_all();}Check(reader.get());});
run("request URL parameters and validators are snapshotted",[]{Fixture f;{std::lock_guard<AdaptiveTree::TreeUpdateThread> l(f.tree.GetTreeUpdMutex());f.tree.ChangeRequest();}Check(f.control.url=="https://old.invalid/live.mpd?token=abc");Check(f.control.headers.at("X-Test")=="snapshot");Check(f.control.headers.at("If-None-Match")=="\"v1\"");Check(f.control.headers.at("If-Modified-Since")=="yesterday");});
run("successful merge preserves current segment identity by PTS",[]{Fixture f;f.Finish();Check(f.tree.Rep()->Timeline().Get(0)->startPTS_==20);Check(f.tree.Rep()->current_segment_==f.tree.Rep()->Timeline().Get(0));Check(f.tree.Rep()->GetNextSegment()->startPTS_==30);});
run("response validators and location update only on success",[]{Fixture f;f.Finish();Check(f.tree.m_manifestRespHeaders.at("etag")=="v2");Check(f.tree.location_=="https://updated.invalid/live.mpd");Check(f.tree.m_totalTime==4000);});
run("new period inserted by original merge logic",[]{Fixture f;f.control.extraPeriod=true;f.Finish();Check(f.tree.m_periods.size()==2);Check(f.tree.m_periods[1]->GetId()=="q");Check(f.tree.m_periods[1]->GetSequence()==10);});
run("HTTP failure never parses or merges",[]{Fixture f;f.control.fail=true;f.control.Release();f.WaitFetch();f.stopped=true;f.tree.GetTreeUpdMutex().Stop();Check(f.control.parses==0);Check(f.tree.m_manifestRespHeaders.at("etag")=="v1");Check(f.tree.Rep()->Timeline().Get(0)->startPTS_==10);});
run("invalid manifest keeps old timeline and validators",[]{Fixture f;f.control.bad=true;f.Finish();Check(f.tree.Rep()->Timeline().Get(0)->startPTS_==10);Check(f.tree.m_manifestRespHeaders.at("etag")=="v1");});
run("playback stop interrupts stalled fetch without merge",[]{Fixture f;f.stopped=true;f.control.changed.notify_all();auto stop=std::async(std::launch::async,[&]{f.tree.GetTreeUpdMutex().Stop();});Check(stop.wait_for(500ms)==std::future_status::ready);stop.get();Check(f.control.parses==0);});
run("stop exits merge wait even while reader pause remains",[]{Fixture f;f.tree.GetTreeUpdMutex().lock();f.control.Release();f.WaitFetch();auto stop=std::async(std::launch::async,[&]{f.stopped=true;f.tree.GetTreeUpdMutex().Stop();});Check(stop.wait_for(500ms)==std::future_status::ready);stop.get();f.tree.GetTreeUpdMutex().unlock();Check(f.control.parses==0);});
run("stop during parse suppresses merge",[]{Fixture f;f.control.releaseParse=false;f.control.Release();f.WaitParse();f.stopped=true;{std::lock_guard<std::mutex> l(f.control.mutex);f.control.releaseParse=true;f.control.changed.notify_all();}f.tree.GetTreeUpdMutex().Stop();Check(f.tree.m_manifestRespHeaders.at("etag")=="v1");});
run("many reader pauses preserve eventual merge",[]{Fixture f;f.tree.GetTreeUpdMutex().lock();f.control.Release();f.WaitFetch();for(int i=0;i<50;++i){f.tree.GetTreeUpdMutex().lock();f.tree.GetTreeUpdMutex().unlock();}Check(!f.control.parseEntered);f.tree.GetTreeUpdMutex().unlock();f.WaitParse();});
run("reader advancing during fetch is matched at merge time",[]{Fixture f;{std::lock_guard<AdaptiveTree::TreeUpdateThread> l(f.tree.GetTreeUpdMutex());f.tree.Rep()->current_segment_=f.tree.Rep()->Timeline().Get(2);}f.Finish();Check(f.tree.Rep()->current_segment_->startPTS_==30);Check(f.tree.Rep()->current_segment_==f.tree.Rep()->Timeline().Get(1));});
run("demand driven update keeps synchronous caller path",[]{Control c;c.released=true;std::atomic<bool> stopped{false};CDashTree tree(c);tree.SetPlaybackStopFlag(stopped);tree.ConfigureRequest();tree.Build(10,"p");tree.Rep()->current_segment_=tree.Rep()->Timeline().Get(1);{std::lock_guard<AdaptiveTree::TreeUpdateThread> l(tree.GetTreeUpdMutex());tree.OnUpdateSegments();}Check(c.calls==1);Check(c.parses==1);Check(tree.Rep()->Timeline().Get(0)->startPTS_==20);});
run("legacy manifests retain locked updater callback",[]{struct Legacy:CDashTree {using CDashTree::CDashTree;std::unique_ptr<ManifestUpdate> PrepareManifestUpdate()override{return {};}void OnUpdateSegments()override{std::unique_lock<std::mutex> l(control.mutex);control.entered=true;control.changed.notify_all();control.changed.wait(l,[&]{return control.released;});}};Control c;std::atomic<bool> stopped{false};Legacy tree(c);tree.Start(stopped);tree.Trigger();c.Wait([&]{return c.entered;});tree.m_updateInterval=3600000;auto reader=std::async(std::launch::async,[&]{std::lock_guard<AdaptiveTree::TreeUpdateThread> l(tree.GetTreeUpdMutex());return true;});Check(reader.wait_for(100ms)==std::future_status::timeout);c.Release();Check(reader.get());stopped=true;tree.GetTreeUpdMutex().Stop();});
std::cout<<pass<<" passed, "<<fail<<" failed\n";return fail?1:0;}
