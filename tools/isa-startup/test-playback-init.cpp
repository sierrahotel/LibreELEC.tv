// SPDX-License-Identifier: GPL-2.0-or-later
#include "common/PlaybackInitPlan.h"
#include <vector>
#include <memory>
#include <iostream>
#include <stdexcept>
namespace { enum {INPUTSTREAM_TYPE_VIDEO=1,INPUTSTREAM_TYPE_AUDIO=2,INPUTSTREAM_TYPE_SUBTITLE=3,LOGDEBUG=0}; }
namespace LOG { template<class... T> void Log(T...) {} }
struct Representation { bool included=false;bool IsIncludedStream(){return included;} };
struct Adaptive { int requests=0,cancels=0;Representation rep;void CancelInitialization(){++cancels;} bool PrefetchInitialization(){++requests;return true;} auto* getRepresentation(){return &rep;} };
struct Info { int type;int GetStreamType(){return type;} };
struct CStream { Adaptive m_adStream;Info m_info;bool m_isEnabled=false,reader=false;void* GetReader(){return reader?this:nullptr;} };
struct CSession {
  std::vector<std::unique_ptr<CStream>> m_streams;PlaybackInit::Plan m_playbackInitPlan;
  CSession(){for(int type:{INPUTSTREAM_TYPE_VIDEO,INPUTSTREAM_TYPE_AUDIO,INPUTSTREAM_TYPE_AUDIO,INPUTSTREAM_TYPE_SUBTITLE}){auto p=std::make_unique<CStream>();p->m_info.type=type;m_streams.push_back(std::move(p));}}
  int GetPeriodId(){return 1;} CStream* GetStream(unsigned i){return i>0&&i<=m_streams.size()?m_streams[i-1].get():nullptr;}
  bool PlanInitialization(int streamid,bool enable);
  void Send(int v=1001,int a=1002,uint32_t cap=PlaybackInit::CAPABILITY){PlaybackInit::Send(cap,v,a,[this](int id,bool on){PlanInitialization(id,on);});}
  int Requests(){int n=0;for(auto& s:m_streams)n+=s->m_adStream.requests;return n;}
};
// PRODUCTION_METHOD
void Check(bool value){if(!value)throw std::runtime_error("assertion failed");}
int main(){int pass=0,fail=0;auto run=[&](const char* name,auto f){try{f();++pass;std::cout<<"PASS "<<name<<"\n";}catch(...){++fail;std::cout<<"FAIL "<<name<<"\n";}};
run("old addon receives no private notification",[]{int calls=0;PlaybackInit::Send(0,1001,1002,[&](int,bool){++calls;});Check(calls==0);});
run("ordinary enable on old host starts no request",[]{CSession s;Check(!s.PlanInitialization(1002,true));Check(s.Requests()==0);});
run("both intended tracks only",[]{CSession s;s.Send();Check(s.Requests()==2);Check(s.GetStream(3)->m_adStream.requests==0);});
run("audio description preference supplied by Kodi",[]{CSession s;s.Send(1001,1003);Check(s.GetStream(2)->m_adStream.requests==0);Check(s.GetStream(3)->m_adStream.requests==1);});
run("video only cancels without prefetch",[]{CSession s;s.Send(1001,-1);Check(s.Requests()==0);});
run("audio only cancels without prefetch",[]{CSession s;s.Send(-1,1002);Check(s.Requests()==0);});
run("no readers enabled or created by planning",[]{CSession s;s.Send();for(auto& p:s.m_streams)Check(!p->reader&&!p->m_isEnabled);});
run("subtitle candidate rejected",[]{CSession s;s.Send(1001,1004);Check(s.Requests()==0);});
run("reversed types rejected",[]{CSession s;s.Send(1002,1001);Check(s.Requests()==0);});
run("unknown ID rejects entire pair",[]{CSession s;s.Send(1001,1999);Check(s.Requests()==0);});
run("stale period rejected",[]{CSession s;s.Send(1,2);Check(s.Requests()==0);});
run("included audio rejected",[]{CSession s;s.GetStream(2)->m_adStream.rep.included=true;s.Send();Check(s.Requests()==0);});
run("enabled track prevents replan",[]{CSession s;s.GetStream(1)->m_isEnabled=true;s.Send();Check(s.Requests()==0);});
run("existing reader prevents replan",[]{CSession s;s.GetStream(2)->reader=true;s.Send();Check(s.Requests()==0);});
run("duplicate commit starts no extra requests",[]{CSession s;s.Send();s.PlanInitialization(PlaybackInit::COMMIT,true);Check(s.Requests()==2);});
run("partial transaction rejected",[]{CSession s;s.PlanInitialization(PlaybackInit::BEGIN,true);s.PlanInitialization(1001,true);s.PlanInitialization(PlaybackInit::COMMIT,true);Check(s.Requests()==0);});
run("duplicate identities invalidate batch",[]{CSession s;s.Send(1001,1001);Check(s.Requests()==0);});
run("third identity invalidates batch",[]{CSession s;s.PlanInitialization(PlaybackInit::BEGIN,true);for(int id:{1001,1002,1003})s.PlanInitialization(id,true);s.PlanInitialization(PlaybackInit::COMMIT,true);Check(s.Requests()==0);});
run("cancel clears incomplete plan",[]{CSession s;s.PlanInitialization(PlaybackInit::BEGIN,true);s.PlanInitialization(1001,true);s.PlanInitialization(PlaybackInit::CANCEL,false);s.PlanInitialization(1002,true);s.PlanInitialization(PlaybackInit::COMMIT,true);Check(s.Requests()==0);});
run("fallback cleanup cancels all pending ownership",[]{CSession s;s.Send();int before=s.GetStream(2)->m_adStream.cancels;s.Send(-1,-1);Check(s.GetStream(2)->m_adStream.cancels==before+1);Check(s.Requests()==2);});
run("replacement starts only the new pair",[]{CSession s;s.Send();s.Send(1001,1003);Check(s.GetStream(2)->m_adStream.requests==1);Check(s.GetStream(3)->m_adStream.requests==1);});
std::cout<<pass<<" passed, "<<fail<<" failed\n";return fail?1:0;}
