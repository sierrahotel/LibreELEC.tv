// SPDX-License-Identifier: GPL-2.0-or-later
#include "common/InitSegmentCache.h"
#include <atomic>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <thread>

using Cache = PLAYLIST::InitSegmentCache;
static const auto T = Cache::Clock::time_point{};
static void Check(bool value) { if (!value) throw std::runtime_error("assertion failed"); }
static Cache::Key Key() { return Cache::MakeKey("https://cdn.invalid/init.mp4?token=a",{},"http://broker:8101",1,2,3); }
static bool Put(Cache& c, const Cache::Key& key, Cache::Bytes bytes={1,2,3,4}, int status=200,
                Cache::Policy policy={}) { return c.Put(key,std::move(bytes),status,policy,T); }
int main()
{
  size_t passed=0,failed=0;
  auto run=[&](const std::string& name,const std::function<void()>& test)
  {
    try { test();++passed; }
    catch(const std::exception& e) { ++failed;std::cerr<<"FAIL "<<name<<": "<<e.what()<<'\n'; }
  };
  run("completed immutable bytes roundtrip",[]{Cache c;auto k=Key();Check(Put(c,k));Check(*c.Get(k,T)==Cache::Bytes({1,2,3,4}));});
  for(int status:{-1,0,201,204,301,304,400,403,404,500})
    run("failed/non-body status "+std::to_string(status),[=]{Cache c;Check(!Put(c,Key(),{1},status));Check(!c.Get(Key(),T));});
  run("empty body not retained",[]{Cache c;Check(!Put(c,Key(),{}));});
  run("partial HTTP response needs explicit byte range",[]{Cache c;Check(!Put(c,Key(),{1},206));auto k=Key();k.headers["range"]="bytes=0-3";Check(Put(c,k,{1,2,3,4},206));});
  for(const char* value:{"no-store","NO-CACHE","public, max-age=0","max-age = \"0\"","max-age=invalid","max-age=60, max-age=0"})
    run(std::string("response policy ")+value,[=]{Cache c;Cache::Policy p;p.control=value;Check(!Put(c,Key(),{1},200,p));});
  for(const char* value:{"no-store","no-cache","max-age=0","max-age = 0"})
    run(std::string("request policy ")+value,[=]{Cache c;auto k=Cache::MakeKey("https://a/init",{{"Cache-Control",value}},"",1,2,3);Check(!Put(c,k));Check(!c.Get(k,T));});
  run("pragma no-cache bypass",[]{Cache c;auto k=Key();k.headers["pragma"]="no-cache";Check(!Put(c,k));});
  for(int field=0;field<10;++field)
    run("request-context isolation "+std::to_string(field),[=]{Cache c;auto a=Key(),b=a;Check(Put(c,a));
      switch(field){case 0:b.url+="x";break;case 1:b.route="8100";break;case 2:b.transport="other";break;
        case 3:++b.adaptation;break;case 4:++b.representation;break;case 5:++b.protection;break;
        case 6:b.headers["range"]="bytes=4-7";break;case 7:b.headers["authorization"]="changed";break;
        case 8:b.headers["cookie"]="changed";break;case 9:++b.period;break;}Check(!c.Get(b,T));});
  run("header-name normalization",[]{Cache c;auto a=Cache::MakeKey("https://a/init",{{"Referer","a"}},"",1,2,3);
    auto b=Cache::MakeKey("https://a/init",{{"referer","a"}},"",1,2,3);Check(Put(c,a));Check(bool(c.Get(b,T)));});
  run("different header values and empty versus absent remain distinct",[]{Cache c;auto a=Key(),b=a;a.headers["referer"]="";Check(Put(c,a));Check(!c.Get(b,T));b.headers["referer"]="different";Check(!c.Get(b,T));});
  run("case-duplicate headers cannot alias a single value",[]{Cache c;auto a=Cache::MakeKey("https://a/init",{{"Cookie","a"},{"cookie","b"}},"",1,2,3);
    auto b=Cache::MakeKey("https://a/init",{{"cookie","ab"}},"",1,2,3);Check(Put(c,a));Check(!c.Get(b,T));});
  run("oversized request context bypass",[]{Cache c;auto k=Key();k.url+=std::string(9000,'x');Check(!Put(c,k));});
  run("non-HTTP URL bypass",[]{Cache c;auto k=Key();k.url="file:///init";Check(!Put(c,k));});
  run("default expiry and exact expiry boundary",[]{Cache c;auto k=Key();Check(Put(c,k));Check(bool(c.Get(k,T+std::chrono::seconds(9))));Check(!c.Get(k,T+std::chrono::seconds(10)));});
  run("server freshness minus Age bounds expiry",[]{Cache c;Cache::Policy p;p.control="private, max-age=5";p.age="3";Check(Put(c,Key(),{1},200,p));Check(bool(c.Get(Key(),T+std::chrono::seconds(1))));Check(!c.Get(Key(),T+std::chrono::seconds(2)));});
  for(const char* age:{"5","6","bad"})
    run(std::string("expired/invalid Age ")+age,[=]{Cache c;Cache::Policy p;p.control="max-age=5";p.age=age;Check(!Put(c,Key(),{1},200,p));});
  run("large max-age cannot extend ten-second lifetime",[]{Cache c;Cache::Policy p;p.control="max-age=9999";Check(Put(c,Key(),{1},200,p));Check(!c.Get(Key(),T+std::chrono::seconds(10)));});
  for(const char* control:{"", "private, max-age=60", "public", "not-public, max-age=60"})
    run(std::string("VFS requires explicit public freshness ")+control,[=]{Cache c;auto k=Key();k.transport="kodi-vfs-cookiefree";Cache::Policy p;p.control=control;Check(!Put(c,k,{1},200,p));});
  run("VFS public fresh response permitted",[]{Cache c;auto k=Key();k.transport="kodi-vfs-cookiefree";Cache::Policy p;p.control="PUBLIC, max-age=60";Check(Put(c,k,{1},200,p));Check(bool(c.Get(k,T)));});
  run("request max-age shortens lifetime",[]{Cache c;auto k=Cache::MakeKey("https://a/init",{{"Cache-Control","max-age=3"}},"",1,2,3);Check(Put(c,k));Check(bool(c.Get(k,T+std::chrono::seconds(2))));Check(!c.Get(k,T+std::chrono::seconds(3)));});
  run("explicit expiry without parsed freshness bypasses",[]{Cache c;Cache::Policy p;p.expires="some HTTP date";Check(!Put(c,Key(),{1},200,p));});
  run("max-age overrides Expires",[]{Cache c;Cache::Policy p;p.expires="past";p.control="max-age=5";Check(Put(c,Key(),{1},200,p));});
  for(int field=0;field<5;++field)
    run("response side effects or incomplete encoding "+std::to_string(field),[=]{Cache c;Cache::Policy p;
      switch(field){case 0:p.setsCookie=true;break;case 1:p.vary="*";break;case 2:p.vary="Cookie";break;
        case 3:p.encoding="gzip";break;case 4:p.encoding="br";break;}Check(!Put(c,Key(),{1},200,p));});
  run("identity encoding permitted",[]{Cache c;Cache::Policy p;p.encoding="identity";Check(Put(c,Key(),{1},200,p));});
  for(const char* length:{"5","bad","4,4"})
    run(std::string("incomplete/invalid Content-Length ")+length,[=]{Cache c;Cache::Policy p;p.length=length;Check(!Put(c,Key(),{1,2,3,4},200,p));});
  run("matching Content-Length permitted",[]{Cache c;Cache::Policy p;p.length="4";Check(Put(c,Key(),{1,2,3,4},200,p));});
  run("per-entry byte bound",[]{Cache c(16,100,3);Check(!Put(c,Key()));});
  run("total byte bound",[]{Cache c(16,3,10);Check(!Put(c,Key()));});
  run("zero-entry configuration",[]{Cache c(0);Check(!Put(c,Key()));});
  run("LRU eviction respects reads",[]{Cache c(2);auto a=Key(),b=a,d=a;b.url+="b";d.url+="c";
    Check(Put(c,a));Check(Put(c,b));Check(bool(c.Get(a,T)));Check(Put(c,d));Check(!c.Get(b,T));Check(bool(c.Get(a,T)));});
  run("byte-limit eviction",[]{Cache c(10,6,4);auto a=Key(),b=a;b.url+="b";Check(Put(c,a));Check(Put(c,b));Check(!c.Get(a,T));Check(bool(c.Get(b,T)));});
  run("replacement accounts bytes once",[]{Cache c(2,8,4);auto a=Key(),b=a;b.url+="b";Check(Put(c,a));Check(Put(c,a));Check(Put(c,b));Check(bool(c.Get(a,T)));});
  run("read handles survive eviction immutably",[]{Cache c(1);auto a=Key(),b=a;b.url+="b";Check(Put(c,a));auto reader=c.Get(a,T);Check(Put(c,b));Check(*reader==Cache::Bytes({1,2,3,4}));});
  run("failed replacement cannot poison a valid entry",[]{Cache c;Check(Put(c,Key()));Check(!Put(c,Key(),{9},500));Check(*c.Get(Key(),T)==Cache::Bytes({1,2,3,4}));});
  run("period/session instances isolated",[]{Cache a,b;Check(Put(a,Key()));Check(!b.Get(Key(),T));});
  run("clear discards old entries and rejects late completion",[]{Cache c;auto old=Key();Check(Put(c,old));c.Clear();Check(!c.Get(old,T));Check(!Put(c,old));auto fresh=old;fresh.generation=c.Generation();Check(Put(c,fresh));Check(bool(c.Get(fresh,T)));});
  run("cleared readers retain immutable bytes",[]{Cache c;Check(Put(c,Key()));auto reader=c.Get(Key(),T);c.Clear();Check(*reader==Cache::Bytes({1,2,3,4}));});
  run("clear restores shared byte budget",[]{Cache c(16,4,4);Check(Put(c,Key()));c.Clear();auto fresh=Key();fresh.generation=c.Generation();fresh.period=99;Check(Put(c,fresh));Check(bool(c.Get(fresh,T)));});
  run("concurrent invalidation rejects stale writers",[]{Cache c;auto old=Key();std::thread clear([&]{c.Clear();});clear.join();std::atomic<bool> rejected{true};std::vector<std::thread> writers;for(int i=0;i<8;++i)writers.emplace_back([&]{if(Put(c,old))rejected=false;});for(auto& writer:writers)writer.join();Check(rejected);});
  run("probe-to-playback replays raw bytes through each consumer",[]{Cache c;Check(Put(c,Key()));auto bytes=c.Get(Key(),T);Cache::Bytes a,b;
    auto first=[&](const uint8_t* p,size_t n,bool){a.insert(a.end(),p,p+n);return true;};
    auto second=[&](const uint8_t* p,size_t n,bool){b.insert(b.end(),p,p+n);return true;};
    Check(Cache::Replay(*bytes,first,[]{return false;}));Check(Cache::Replay(*bytes,second,[]{return false;}));Check(a==b&&a==*bytes);});
  run("chunking and final chunk convention",[]{Cache::Bytes bytes(70000,1);size_t count=0,last=0,total=0;
    Check(Cache::Replay(bytes,[&](const uint8_t*,size_t n,bool end){Check(n<=32768);++count;last+=end;total+=n;return true;},[]{return false;}));Check(count==3&&last==1&&total==bytes.size());});
  run("cancel before replay",[]{int count=0;Check(!Cache::Replay(Cache::Bytes{1},[&](const uint8_t*,size_t,bool){++count;return true;},[]{return true;}));Check(!count);});
  run("cancel between chunks",[]{bool stop=false;int count=0;Check(!Cache::Replay(Cache::Bytes(70000),[&](const uint8_t*,size_t,bool){++count;stop=true;return true;},[&]{return stop;}));Check(count==1);});
  run("consumer failure stops replay",[]{Check(!Cache::Replay(Cache::Bytes{1},[](const uint8_t*,size_t,bool){return false;},[]{return false;}));});
  run("empty replay rejected",[]{Check(!Cache::Replay({},[](const uint8_t*,size_t,bool){return true;},[]{return false;}));});
  run("concurrent readers and writers",[]{Cache c;std::atomic<bool> valid{true};std::vector<std::thread> workers;
    for(int id=0;id<12;++id)workers.emplace_back([&,id]{auto key=Key();key.url+=std::to_string(id);for(int i=0;i<100;++i){if(!Put(c,key))valid=false;auto bytes=c.Get(key,T);if(!bytes||*bytes!=Cache::Bytes({1,2,3,4}))valid=false;}});
    for(auto& worker:workers) worker.join();
    Check(valid);});
  std::cout<<passed<<'/'<<passed+failed<<" initialization-reuse cases passed\n";
  return failed?1:0;
}
