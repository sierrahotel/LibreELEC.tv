// SPDX-License-Identifier: GPL-2.0-or-later
#include "common/StartupDownload.h"
#include "utils/LoopbackTransfer.h"
#include <algorithm>
#include <future>
#include <iostream>
#include <stdexcept>
#include <set>

using Job = adaptive::StartupDownload;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
static void Check(bool value) { if (!value) throw std::runtime_error("assertion failed"); }
static Job::Request Request() { return {"https://cdn.invalid/init?token=a",{{"Range","bytes=0-3"}},"regional"}; }
static bool Collect(Job& job, std::vector<uint8_t>& bytes)
{
  return job.Consume([&](const uint8_t* data,size_t size,bool){bytes.insert(bytes.end(),data,data+size);return true;},[]{return false;});
}
template<class Predicate> static void Until(Predicate predicate)
{
  const auto end=Clock::now()+3s;
  while(!predicate()) { if(Clock::now()>end)throw std::runtime_error("timed out");std::this_thread::yield(); }
}
struct Probe
{
  explicit Probe(int& alive):count(alive){++count;}
  ~Probe(){--count;}
  int& count;
};
int main(int argc,char** argv)
{
  size_t passed=0,failed=0;
  auto run=[&](const std::string& name,auto test)
  {
    try { test();++passed;std::cout<<"PASS "<<name<<'\n'; }
    catch(const std::exception& error){++failed;std::cerr<<"FAIL "<<name<<": "<<error.what()<<'\n';}
  };
  run("original bytes delivered exactly once",[]{Job j(Request(),nullptr,[](Job& q){Check(q.Publish({1,2,3,4},true));return Job::Result{true,123};});std::vector<uint8_t> bytes;Check(Collect(j,bytes));Check(bytes==std::vector<uint8_t>({1,2,3,4}));Check(!Collect(j,bytes));Check(j.Bytes()==4&&j.Speed()==123);});
  for(int field=0;field<4;++field)run("request identity "+std::to_string(field),[=]{auto a=Request(),b=a;switch(field){case 0:b.url+="x";break;case 1:b.headers["Range"]="bytes=4-7";break;case 2:b.route="direct";break;case 3:b.headers["Authorization"]="different";break;}Check(!(a==b));});
  run("snapshot independent of caller mutations",[]{auto r=Request();Job j(r,nullptr,[](Job& q){Check(q.Context()==Request());Check(q.Publish({7},true));return Job::Result{true};});r.url="other";r.headers.clear();std::vector<uint8_t> bytes;Check(Collect(j,bytes));Check(j.Context()==Request());});
  run("two downloads overlap before either consumer runs",[]{std::atomic<int> started{0};auto work=[&](Job& q){++started;Until([&]{return started==2||q.Stopped();});return Job::Result{q.Publish({9},true)};};Job a(Request(),nullptr,work),b(Request(),nullptr,work);std::vector<uint8_t> x,y;Check(Collect(a,x)&&Collect(b,y));Check(x==y&&x.size()==1);});
  run("out of order completion preserves per-request bytes",[]{std::atomic<bool> second{false};Job a(Request(),nullptr,[&](Job& q){Until([&]{return second.load();});return Job::Result{q.Publish({1},true)};});Job b(Request(),nullptr,[&](Job& q){const bool ok=q.Publish({2},true);second=true;return Job::Result{ok};});std::vector<uint8_t> x,y;Check(Collect(a,x)&&Collect(b,y));Check(x[0]==1&&y[0]==2);});
  run("bounded buffering backpressures the producer",[]{std::atomic<int> published{0};Job j(Request(),nullptr,[&](Job& q){for(int i=0;i<20;++i){if(!q.Publish(std::vector<uint8_t>(Job::CHUNK_BYTES,uint8_t(i)),i==19))return Job::Result{};++published;}return Job::Result{true};});Until([&]{return published>=8;});Check(j.Buffered()<=Job::BUFFER_BYTES&&published==8);std::vector<uint8_t> bytes;Check(Collect(j,bytes));Check(bytes.size()==20*Job::CHUNK_BYTES);for(int i=0;i<20;++i)Check(bytes[i*Job::CHUNK_BYTES]==i);});
  run("oversized and empty producer chunks rejected",[]{Job j(Request(),nullptr,[](Job& q){Check(!q.Publish({},false));Check(!q.Publish(std::vector<uint8_t>(Job::CHUNK_BYTES+1),false));return Job::Result{};});std::vector<uint8_t> bytes;Check(!Collect(j,bytes)&&bytes.empty());});
  run("final-chunk flags remain transport supplied",[]{Job j(Request(),nullptr,[](Job& q){Check(q.Publish({1},false));Check(q.Publish({2},true));return Job::Result{true};});int last=0;Check(j.Consume([&](const uint8_t*,size_t,bool flag){last+=flag;return true;},[]{return false;}));Check(last==1);});
  run("chunked transfers do not invent a final flag",[]{Job j(Request(),nullptr,[](Job& q){Check(q.Publish({1},false));return Job::Result{true};});Check(j.Consume([](const uint8_t*,size_t,bool flag){Check(!flag);return true;},[]{return false;}));});
  run("transport failure does not become successful EOF",[]{Job j(Request(),nullptr,[](Job&){return Job::Result{};});std::vector<uint8_t> bytes;Check(!Collect(j,bytes));});
  run("partial body followed by error returns failure",[]{Job j(Request(),nullptr,[](Job& q){Check(q.Publish({1},false));return Job::Result{};});std::vector<uint8_t> bytes;Check(!Collect(j,bytes));Check(bytes==std::vector<uint8_t>({1}));});
  run("producer exception becomes request failure",[]{Job j(Request(),nullptr,[](Job&)->Job::Result{throw std::runtime_error("origin error");});std::vector<uint8_t> bytes;Check(!Collect(j,bytes));});
  run("consumer failure cancels a blocked producer",[]{Job j(Request(),nullptr,[](Job& q){while(q.Publish(std::vector<uint8_t>(Job::CHUNK_BYTES),false)){}return Job::Result{};});Check(!j.Consume([](const uint8_t*,size_t,bool){return false;},[]{return false;}));Check(j.Stopped());});
  run("local cancellation wakes a blocked producer",[]{std::atomic<bool> started{false};Job j(Request(),nullptr,[&](Job& q){started=true;while(q.Publish(std::vector<uint8_t>(Job::CHUNK_BYTES),false)){}return Job::Result{};});Until([&]{return started&&j.Buffered()==Job::BUFFER_BYTES;});j.Cancel();std::vector<uint8_t> bytes;Check(!Collect(j,bytes));});
  run("parent stop cancels queued delivery",[]{std::atomic<bool> stopping{true};Job j(Request(),&stopping,[](Job&)->Job::Result{throw std::runtime_error("must not run");});std::vector<uint8_t> bytes;Check(!Collect(j,bytes)&&bytes.empty());});
  run("stop while waiting wakes consumer and producer",[]{std::atomic<bool> stopping{false},entered{false};Job j(Request(),&stopping,[&](Job& q){entered=true;Until([&]{return q.Stopped();});return Job::Result{};});auto reader=std::async(std::launch::async,[&]{std::vector<uint8_t> bytes;return Collect(j,bytes);});Until([&]{return entered.load();});stopping=true;Check(reader.wait_for(1s)==std::future_status::ready&&!reader.get());});
  run("sink stop cancels delivery",[]{Job j(Request(),nullptr,[](Job& q){return Job::Result{q.Publish({1},true)};});Check(!j.Consume([](const uint8_t*,size_t,bool){return true;},[]{return true;}));Check(j.Stopped());});
  run("destruction joins unused backpressured work",[]{auto start=Clock::now();{Job j(Request(),nullptr,[](Job& q){while(q.Publish(std::vector<uint8_t>(Job::CHUNK_BYTES),false)){}return Job::Result{};});Until([&]{return j.Buffered()==Job::BUFFER_BYTES;});}Check(Clock::now()-start<1s);});
  run("independent requests remain independent after failure",[]{Job a(Request(),nullptr,[](Job&){return Job::Result{};});Job b(Request(),nullptr,[](Job& q){return Job::Result{q.Publish({2},true)};});std::vector<uint8_t> x,y;Check(!Collect(a,x)&&Collect(b,y)&&y[0]==2);});
  run("multiple consumers cannot claim one response",[]{Job j(Request(),nullptr,[](Job& q){return Job::Result{q.Publish({1},true)};});std::atomic<int> successes{0};std::thread a([&]{std::vector<uint8_t> bytes;if(Collect(j,bytes))++successes;}),b([&]{std::vector<uint8_t> bytes;if(Collect(j,bytes))++successes;});a.join();b.join();Check(successes==1);});
  using Window=adaptive::StartupWindow<Probe>;
  auto plans=[](int count,int& alive,int& maximum){std::vector<Window::Plan> result;for(int i=0;i<count;++i)result.emplace_back(i,[&]{auto p=std::make_unique<Probe>(alive);maximum=std::max(maximum,alive);return p;});return result;};
  run("empty window starts no work",[&]{int alive=0,max=0;Window w(plans(0,alive,max),nullptr);Check(w.Active()==0&&max==0);});
  run("one candidate stays on serial path",[&]{int alive=0,max=0;Window w(plans(1,alive,max),nullptr);Check(!w.Get(0)&&max==0);});
  run("window retains no more than two requests",[&]{int alive=0,max=0;{Window w(plans(8,alive,max),nullptr);Check(alive==2&&w.Active()==2);for(int i=0;i<8;++i){Check(w.Get(i));w.Complete(i);Check(alive<=2);}Check(w.Active()==0);}Check(alive==0&&max==2);});
  run("unconsumed responses retain their window slots",[&]{int alive=0,max=0;Window w(plans(4,alive,max),nullptr);Check(w.Get(0)&&w.Get(1)&&!w.Get(2));w.Complete(99);Check(!w.Get(2)&&alive==2);});
  run("stop prevents window refill",[&]{int alive=0,max=0;std::atomic<bool> stop{false};Window w(plans(4,alive,max),&stop);stop=true;w.Complete(0);Check(alive==1&&!w.Get(2));});
  run("stopped window starts no requests",[&]{int alive=0,max=0;std::atomic<bool> stop{true};Window w(plans(4,alive,max),&stop);Check(alive==0);});
  run("ineligible factories leave space for later requests",[&]{int alive=0,max=0;auto p=plans(4,alive,max);p[0].second=[](){return std::unique_ptr<Probe>{};};Window w(std::move(p),nullptr);Check(!w.Get(0)&&w.Get(1)&&w.Get(2)&&alive==2);});
  run("duplicate identities cannot create an extra worker",[&]{int alive=0,max=0;auto p=plans(4,alive,max);p[1].first=0;Window w(std::move(p),nullptr);Check(max==2&&w.Get(0)&&w.Get(2));});
  if(argc>1)run("real HTTP original requests overlap and are consumed once",[&]
  {
    std::atomic<bool> stop{false};std::string base=argv[1];
    auto work=[&](Job& q)
    {
      UTILS::CURL::LoopbackTransfer transfer(q.Context().url,stop,{},&q.Cancellation());
      transfer.AddHeader("X-Test","original-owner");
      Check(transfer.Open()==200);
      for(;;){std::vector<uint8_t> bytes(Job::CHUNK_BYTES);size_t n=transfer.Read(bytes.data(),bytes.size());if(transfer.Failed())return Job::Result{};if(!n)return Job::Result{true,transfer.Speed()};bytes.resize(n);if(!q.Publish(std::move(bytes),transfer.IsEOF()))return Job::Result{};}
    };
    Job a({base+"/parallel/a",{},"direct"},&stop,work),b({base+"/parallel/b",{},"direct"},&stop,work);
    std::vector<uint8_t> x,y;Check(Collect(a,x)&&Collect(b,y));Check(std::string(x.begin(),x.end())=="original-a");Check(std::string(y.begin(),y.end())=="original-b");Check(!Collect(a,x));
  });
  if(argc>1)run("local relay request cancellation interrupts a stalled body",[&]
  {
    std::atomic<bool> stop{false},cancel{false};std::string url=std::string(argv[1])+"/stall";
    UTILS::CURL::LoopbackTransfer transfer(url,stop,{},&cancel);Check(transfer.Open()==200);
    auto read=std::async(std::launch::async,[&]{char byte;return transfer.Read(&byte,1);});cancel=true;Check(read.wait_for(1s)==std::future_status::ready);Check(read.get()==0&&transfer.Failed());
  });
  std::cout<<passed<<'/'<<passed+failed<<" startup-download cases passed\n";return failed?1:0;
}
