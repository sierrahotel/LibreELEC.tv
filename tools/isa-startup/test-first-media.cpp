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

struct Origin
{
  std::mutex mutex;std::condition_variable changed;
  size_t starts=0,required=1,failures=0;
  bool released=false,closed=false;
  std::vector<std::pair<int,uint64_t>> requests;
  bool Fetch(int stream,uint64_t segment,const std::atomic<bool>& stopped)
  {
    std::unique_lock<std::mutex> lock(mutex);
    requests.emplace_back(stream,segment);++starts;changed.notify_all();
    while(!closed&&!stopped&&!released&&starts<required)changed.wait_for(lock,25ms);
    if(closed||stopped)return false;
    if(failures){--failures;return false;}
    return true;
  }
  void Close(){std::lock_guard<std::mutex> lock(mutex);closed=true;changed.notify_all();}
  void Wait(size_t count){std::unique_lock<std::mutex> lock(mutex);Check(changed.wait_for(lock,2s,[&]{return starts>=count;}));}
  size_t Count(int id,uint64_t segment){std::lock_guard<std::mutex> lock(mutex);return std::count(requests.begin(),requests.end(),std::make_pair(id,segment));}
};
struct Chooser : CHOOSER::IRepresentationChooser
{
  size_t selections=0;
  CRepresentation* GetNextRepresentation(CAdaptationSet*,CRepresentation* current) override{++selections;return current;}
};
struct Tree : AdaptiveTree
{
  TreeType type=TreeType::DASH;
  std::mutex updateMutex;std::condition_variable updateChanged;bool updateEntered=false,releaseUpdate=false;
  TreeType GetTreeType() const override{return type;}
  bool Open(std::string_view,const std::map<std::string,std::string>&,const std::string&) override{return false;}
  Tree* Clone() const override{return new Tree;}
  void Setup(CPeriod* period,Chooser* chooser,const std::atomic<bool>& stopping){m_currentPeriod=period;m_reprChooser=chooser;SetPlaybackStopFlag(stopping);}
  void StartBusyUpdate(){m_updateInterval=1;GetTreeUpdMutex().Initialize(this);std::unique_lock<std::mutex> lock(updateMutex);Check(updateChanged.wait_for(lock,2s,[&]{return updateEntered;}));}
  void EndBusyUpdate(){{std::lock_guard<std::mutex> lock(updateMutex);releaseUpdate=true;updateChanged.notify_all();}GetTreeUpdMutex().Stop();}
  ~Tree() override{EndBusyUpdate();}
  void OnUpdateSegments() override{std::unique_lock<std::mutex> lock(updateMutex);updateEntered=true;updateChanged.notify_all();updateChanged.wait(lock,[&]{return releaseUpdate;});}
};
struct Stream : AdaptiveStream
{
  Origin& origin;std::atomic<bool>& stopped;int id;size_t initRequests=0;
  Stream(Tree* tree,CAdaptationSet* adp,CRepresentation* rep,Origin& source,std::atomic<bool>& stop,int identity):AdaptiveStream(tree,adp,rep),origin(source),stopped(stop),id(identity){}
  bool Download(const DownloadInfo&,std::vector<uint8_t>&) override{throw std::runtime_error("unexpected SIDX");}
  bool DownloadSegment(const DownloadInfo& info) override
  {
    const bool init=info.m_segmentBuffer->segment.IsInitialization();
    if(init)++initRequests;
    else if(!origin.Fetch(id,info.m_segmentBuffer->segment_number,stopped))return false;
    const auto& bytes=init?Init:Media;
    {std::lock_guard<std::mutex> lock(thread_data_->mutex_rw_);m_tree->OnDataArrived(info.m_segmentBuffer->segment_number,0,m_decrypterIv,bytes.data(),bytes.size(),info.m_segmentBuffer->buffer,0,true);}
    thread_data_->signal_rw_.notify_all();return true;
  }
  struct Snapshot{size_t read,available,valid;uint64_t offset,pts,absolutePts;const CSegment* current;std::vector<uint8_t> init;};
  Snapshot State(){std::lock_guard<std::mutex> lock(thread_data_->mutex_dl_);return {segment_read_pos_,available_segment_buffers_,valid_segment_buffers_,absolute_position_,currentPTSOffset_,absolutePTSOffset_,current_rep_->current_segment_,segment_buffers_[0]->buffer};}
  void Pending(bool value){m_firstMediaPrimePending=value;}
  void MarkStopped(){std::lock_guard<std::mutex> lock(thread_data_->mutex_dl_);state_=STOPPED;}
  void OccupyWorker(){std::lock_guard<std::mutex> lock(thread_data_->mutex_dl_);worker_processing_=true;}
  void ReleaseWorker(){std::lock_guard<std::mutex> lock(thread_data_->mutex_dl_);worker_processing_=false;}
  void HoldDownload(std::function<void()> work){std::lock_guard<std::mutex> lock(thread_data_->mutex_dl_);work();}
};
struct Fixture
{
  std::atomic<bool> stopping{false};Tree tree;Chooser chooser;CPeriod period;CAdaptationSet adp{&period};CRepresentation rep{&adp};Origin& origin;std::unique_ptr<Stream> stream;
  Fixture(Origin& source,int id=1,StreamType type=StreamType::VIDEO,bool twoSegments=false):origin(source)
  {
    tree.Setup(&period,&chooser,stopping);adp.SetStreamType(type);rep.SetContainerType(ContainerType::MP4);rep.SetTimescale(1000);rep.SetScaling();rep.SetStartNumber(10);
    CSegmentTemplate format;format.SetInitialization("https://test.invalid/init.mp4");format.SetMedia("https://test.invalid/$Number$.mp4");rep.SetSegmentTemplate(format);
    CSegment init;init.SetIsInitialization(true);rep.SetInitSegment(init);
    for(size_t i=0;i<(twoSegments?2:1);++i){CSegment segment;segment.startPTS_=1000+i*2000;segment.m_endPts=3000+i*2000;segment.m_number=10+i;rep.Timeline().Add(segment);}
    stream=std::make_unique<Stream>(&tree,&adp,&rep,origin,stopping,id);Check(stream->start_stream());
  }
  ~Fixture(){origin.Close();stream.reset();}
  void ConsumeInit(){uint8_t bytes[4];Check(stream->read(bytes,4)==4);Check(std::vector<uint8_t>(bytes,bytes+4)==Init);}
  void ReadMedia(){uint8_t bytes[4];Check(stream->read(bytes,4)==4);Check(std::vector<uint8_t>(bytes,bytes+4)==Media);}
};
int main()
{
  size_t passed=0,failed=0;
  auto run=[&](const std::string& name,auto test){try{test();++passed;std::cout<<"PASS "<<name<<'\n';}catch(const std::exception& e){++failed;std::cerr<<"FAIL "<<name<<": "<<e.what()<<'\n';}};
  run("priming preserves init bytes position and timing",[]{Origin origin;Fixture f(origin);uint8_t bytes[2];Check(f.stream->read(bytes,2)==2);const auto before=f.stream->State();Check(f.stream->PrimeFirstMedia());const auto after=f.stream->State();Check(after.read==before.read&&after.offset==before.offset&&after.pts==before.pts&&after.absolutePts==before.absolutePts&&after.current==before.current&&after.init==before.init);Check(after.available==2&&after.valid==2);Check(f.stream->read(bytes,2)==2&&bytes[0]==7&&bytes[1]==6);f.ReadMedia();Check(origin.Count(1,10)==1);});
  run("video and audio requests start before either body is available",[]{Origin origin;origin.required=2;Fixture video(origin,1),audio(origin,2,StreamType::AUDIO);const auto begin=std::chrono::steady_clock::now();Check(video.stream->PrimeFirstMedia());Check(std::chrono::steady_clock::now()-begin<1s);Check(audio.stream->PrimeFirstMedia());origin.Wait(2);video.ConsumeInit();audio.ConsumeInit();video.ReadMedia();audio.ReadMedia();Check(origin.Count(1,10)==1&&origin.Count(2,10)==1);});
  run("repeated priming is a no-op",[]{Origin origin;Fixture f(origin);Check(f.stream->NeedsFirstMediaPrime());Check(f.stream->PrimeFirstMedia());Check(!f.stream->NeedsFirstMediaPrime());for(int i=0;i<20;++i)Check(!f.stream->PrimeFirstMedia());f.ConsumeInit();f.ReadMedia();Check(origin.Count(1,10)==1);});
  run("ordinary demand-driven playback remains usable",[]{Origin origin;Fixture f(origin);f.ConsumeInit();f.ReadMedia();Check(origin.Count(1,10)==1);Check(!f.stream->PrimeFirstMedia());});
  run("primed first segment is followed by the correct next segment",[]{Origin origin;Fixture f(origin,1,StreamType::VIDEO,true);Check(f.stream->PrimeFirstMedia());f.ConsumeInit();f.ReadMedia();origin.Wait(2);f.ReadMedia();Check(origin.Count(1,10)==1&&origin.Count(1,11)==1);});
  run("subtitles retain ordinary fetching",[]{Origin origin;Fixture f(origin,1,StreamType::SUBTITLE);Check(!f.stream->PrimeFirstMedia());Check(origin.starts==0);});
  run("HLS retains ordinary fetching",[]{Origin origin;Fixture f(origin);f.tree.type=TreeType::HLS;Check(!f.stream->PrimeFirstMedia());Check(origin.starts==0);});
  run("metadata initialization fixation is respected",[]{Origin origin;Fixture f(origin);f.stream->FixateInitialization(true);Check(!f.stream->PrimeFirstMedia());Check(origin.starts==0);});
  run("stopped playback queues no media",[]{Origin origin;Fixture f(origin);f.stopping=true;Check(!f.stream->PrimeFirstMedia());Check(origin.starts==0);});
  run("stopped stream queues no media",[]{Origin origin;Fixture f(origin);f.stream->MarkStopped();Check(!f.stream->PrimeFirstMedia());Check(origin.starts==0);});
  run("busy worker queues no duplicate request",[]{Origin origin;Fixture f(origin);f.stream->OccupyWorker();Check(!f.stream->PrimeFirstMedia());f.stream->ReleaseWorker();Check(origin.starts==0);});
  run("manifest update busy defers without waiting",[]{Origin origin;Fixture f(origin);f.tree.StartBusyUpdate();const auto before=std::chrono::steady_clock::now();Check(!f.stream->PrimeFirstMedia());Check(std::chrono::steady_clock::now()-before<100ms);f.tree.EndBusyUpdate();Check(f.stream->PrimeFirstMedia());});
  run("transport failure keeps existing retry path",[]{Origin origin;origin.failures=1;Fixture f(origin);Check(f.stream->PrimeFirstMedia());f.ConsumeInit();f.ReadMedia();Check(origin.Count(1,10)==2);});
  run("stop wakes an in-flight primed request",[]{Origin origin;origin.required=2;Fixture f(origin);Check(f.stream->PrimeFirstMedia());origin.Wait(1);f.stopping=true;f.stream->Stop();});
  run("priming honors an existing nonzero segment anchor",[]{Origin origin;Fixture f(origin,1,StreamType::VIDEO,true);f.rep.current_segment_=f.rep.Timeline().Get(0);const auto before=f.stream->State();Check(f.stream->PrimeFirstMedia());Check(f.stream->State().current==before.current);f.ConsumeInit();f.ReadMedia();Check(origin.Count(1,10)==0&&origin.Count(1,11)==1);});
  run("priming does not advance observer timestamps",[]{struct Observer:AdaptiveStreamObserver{int changes=0;void OnSegmentChanged(AdaptiveStream*)override{++changes;}void OnStreamChange(AdaptiveStream*)override{}}observer;Origin origin;Fixture f(origin);f.stream->set_observer(&observer);Check(f.stream->PrimeFirstMedia());Check(observer.changes==0);f.ConsumeInit();Check(observer.changes==0);f.ReadMedia();Check(observer.changes==1);});
  run("busy download mutex defers without waiting",[]{Origin origin;Fixture f(origin);std::promise<void> entered,release;auto released=release.get_future();std::thread owner([&]{f.stream->HoldDownload([&]{entered.set_value();released.wait();});});entered.get_future().wait();const auto begin=std::chrono::steady_clock::now();const bool primed=f.stream->PrimeFirstMedia();const auto duration=std::chrono::steady_clock::now()-begin;release.set_value();owner.join();Check(!primed&&duration<100ms);Check(f.stream->PrimeFirstMedia());});
  run("a current media buffer cannot be re-primed",[]{Origin origin;Fixture f(origin);Check(f.stream->PrimeFirstMedia());f.ConsumeInit();f.ReadMedia();f.stream->Pending(true);Check(!f.stream->PrimeFirstMedia());Check(origin.Count(1,10)==1);});
  run("non-MP4 representation keeps ordinary fetching",[]{Origin origin;Fixture f(origin);f.rep.SetContainerType(ContainerType::WEBM);Check(!f.stream->PrimeFirstMedia());Check(origin.starts==0);});
  run("end of timeline queues no invalid segment",[]{Origin origin;Fixture f(origin);f.rep.current_segment_=f.rep.Timeline().GetBack();Check(!f.stream->PrimeFirstMedia());Check(origin.starts==0);});
  run("priming preserves first and following rendition-choice timing",[]{Origin baselineOrigin,primedOrigin;Fixture baseline(baselineOrigin,1,StreamType::VIDEO,true),primed(primedOrigin,2,StreamType::VIDEO,true);baseline.ConsumeInit();baseline.ReadMedia();Check(primed.stream->PrimeFirstMedia());primed.ConsumeInit();primed.ReadMedia();Check(primed.chooser.selections==baseline.chooser.selections);baselineOrigin.Wait(2);primedOrigin.Wait(2);baseline.ReadMedia();primed.ReadMedia();Check(primed.chooser.selections==baseline.chooser.selections);});
  std::cout<<passed<<'/'<<passed+failed<<" first-media cases passed\n";return failed?1:0;
}
