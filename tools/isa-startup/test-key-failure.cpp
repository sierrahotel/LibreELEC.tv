// SPDX-License-Identifier: GPL-2.0-or-later
#include "decrypters/widevine/KeyFailure.h"
#include <algorithm>
#include <list>
#include <string>
#include <stdexcept>
#include <iostream>
#include <thread>
using DRM::KeyFailure;
using Key = KeyFailure::Key;
using Clock = KeyFailure::Clock;
auto testNow = Clock::time_point{};
int checks = 0, notifications = 0, label = 0;
void Check(bool b, const char* name=nullptr) { ++checks; if (!b) throw std::runtime_error(name ? name : "check " + std::to_string(checks)); }
constexpr int LOGERROR=1, LOGDEBUG=2, QUEUE_ERROR=1;
namespace LOG { template<class... T> void Log(int, const char*, T...) {} template<class... T> void LogF(int, const char*, T...) {} }
namespace DRM::STARTUP_FAILURE { inline bool enabled=false; inline bool Report(const char*, int = 0) { return enabled; } }
namespace kodi {
namespace addon { class CInstanceVideoCodec {}; std::string GetLocalizedString(int n) { label=n; return "localized error"; } }
void QueueNotification(int, const char*, const std::string&) { ++notifications; }
}
namespace STRING { std::string ToHexadecimal(const uint8_t*, size_t) { return "test-id"; } }
struct Crypto { unsigned numSubSamples=0; const uint16_t* clearBytes=nullptr; const uint32_t* cipherBytes=nullptr; };
struct DEMUX_PACKET { Crypto* cryptoInfo=nullptr; int iSize=1; const uint8_t* key=nullptr; size_t size=0; bool drain=false; };
namespace media {
struct CdmVideoFrame { int Timestamp() const { return 0; } };
void ToCdmInputBuffer(const DEMUX_PACKET* p, std::vector<cdm::SubsampleEntry>*, cdm::InputBuffer_2* b) {
 static uint8_t byte=0; b->data=p->drain ? nullptr : &byte; b->key_id=p->key; b->key_id_size=p->size;
}
}
enum VIDEOCODEC_RETVAL { VC_ERROR=-1, VC_NONE=0, VC_EOF=1 };
struct Adapter {
 int calls=0; cdm::Status status=cdm::kNoKey;
 cdm::Status DecryptAndDecodeFrame(const cdm::InputBuffer_2&, media::CdmVideoFrame*, kodi::addon::CInstanceVideoCodec*) { ++calls; return status; }
};
struct CWVCencSingleSampleDecrypter {
 struct WVSKEY { Key m_keyId; cdm::KeyStatus status; bool operator==(const WVSKEY& k) const { return m_keyId==k.m_keyId; } };
 std::vector<WVSKEY> m_keys;
 KeyFailure m_keyFailure;
 Adapter m_wvCdmAdapter;
 std::list<media::CdmVideoFrame> m_videoFrames;
 bool m_isDrained=false;
 void CheckLicenseRenewal() {}
 void AddSessionKey(const uint8_t*,size_t,uint32_t);
 VIDEOCODEC_RETVAL DecryptAndDecodeVideo(kodi::addon::CInstanceVideoCodec*,const DEMUX_PACKET*);
};
// PRODUCTION_CALLBACK
// PRODUCTION_DECODE

int main() {
 try {
  const Key a{1,2}, b{3,4}; const auto zero=Clock::time_point{};
  for (auto status : {cdm::kUsable, cdm::kStatusPending, cdm::kExpired, cdm::kReleased,
                       cdm::kOutputDownscaled, static_cast<cdm::KeyStatus>(100)}) {
   KeyFailure f; f.Update(a,status);
   Check(!f.Observe(a,cdm::kNoKey,zero).terminal);
   Check(!f.Observe(a,cdm::kNoKey,zero+std::chrono::hours(1)).terminal);
  }
  KeyFailure missing;
  Check(!missing.Observe(a,cdm::kNoKey,zero).terminal);
  Check(!missing.Observe(a,cdm::kNoKey,zero+std::chrono::hours(1)).terminal);
  for (auto status : {cdm::kOutputRestricted,cdm::kInternalError}) {
   KeyFailure f; f.Update(a,status);
   Check(!f.Observe(a,cdm::kNoKey,zero).terminal);
   Check(!f.Observe(a,cdm::kNoKey,zero+std::chrono::milliseconds(1999)).terminal);
   auto r=f.Observe(a,cdm::kNoKey,zero+KeyFailure::GRACE);
   Check(r.terminal && r.notify && f.Failed());
   Check(r.reason==(status==cdm::kOutputRestricted ? KeyFailure::Reason::OutputRestricted : KeyFailure::Reason::InternalError));
   Check(!f.Observe(a,cdm::kNoKey,zero+std::chrono::seconds(4)).notify);
  }
  KeyFailure recover;recover.Update(a,cdm::kOutputRestricted);
  recover.Observe(a,cdm::kNoKey,zero); recover.Update(a,cdm::kUsable);
  Check(!recover.Observe(a,cdm::kNoKey,zero+std::chrono::seconds(3)).terminal);
  recover.Update(a,cdm::kInternalError);
  Check(!recover.Observe(a,cdm::kNoKey,zero+std::chrono::seconds(4)).terminal);
  recover.Progress(a);
  Check(!recover.Observe(a,cdm::kNoKey,zero+std::chrono::seconds(8)).terminal);
  recover.Update(a,cdm::kStatusPending);
  Check(!recover.Observe(a,cdm::kNoKey,zero+std::chrono::seconds(20)).terminal);
  KeyFailure rotation;rotation.Update(a,cdm::kOutputRestricted);rotation.Update(b,cdm::kInternalError);
  rotation.Observe(a,cdm::kNoKey,zero);
  Check(!rotation.Observe(b,cdm::kNoKey,zero+std::chrono::seconds(5)).terminal);
  Check(!rotation.Observe(a,cdm::kDecodeError,zero+std::chrono::seconds(5)).terminal);

  // Actual callback and complete video decode function, with only transport,
  // CDM output and time controlled. No real licence/CDM payload is used.
  DEMUX_PACKET p; p.key=a.data();p.size=a.size();
  for (auto status : {cdm::kOutputRestricted,cdm::kInternalError}) {
   CWVCencSingleSampleDecrypter d;testNow=zero;int before=notifications;
   d.AddSessionKey(a.data(),a.size(),status);
   Check(d.DecryptAndDecodeVideo(nullptr,&p)==VC_EOF && notifications==before);
   testNow+=KeyFailure::GRACE;
   Check(d.DecryptAndDecodeVideo(nullptr,&p)==VC_ERROR && notifications==before+1,"persistent CDM failure notification");
   Check(label==(status==cdm::kOutputRestricted ? 30247 : 30248));
   int calls=d.m_wvCdmAdapter.calls;
   for(int i=0;i<100;++i) Check(d.DecryptAndDecodeVideo(nullptr,&p)==VC_ERROR);
   Check(notifications==before+1 && d.m_wvCdmAdapter.calls==calls);
  }
  CWVCencSingleSampleDecrypter delayed;testNow=zero;int before=notifications;
  Check(delayed.DecryptAndDecodeVideo(nullptr,&p)==VC_EOF);
  testNow+=std::chrono::seconds(10);
  Check(delayed.DecryptAndDecodeVideo(nullptr,&p)==VC_EOF && notifications==before);
  delayed.AddSessionKey(a.data(),a.size(),cdm::kOutputRestricted);
  Check(delayed.DecryptAndDecodeVideo(nullptr,&p)==VC_EOF);
  delayed.AddSessionKey(a.data(),a.size(),cdm::kUsable);
  delayed.m_wvCdmAdapter.status=cdm::kSuccess;
  testNow+=KeyFailure::GRACE;
  Check(delayed.DecryptAndDecodeVideo(nullptr,&p)==VC_NONE && notifications==before);
  CWVCencSingleSampleDecrypter drain;drain.AddSessionKey(a.data(),a.size(),cdm::kOutputRestricted);
  DEMUX_PACKET empty=p;empty.drain=true;
  testNow=zero;drain.DecryptAndDecodeVideo(nullptr,&empty);testNow+=std::chrono::seconds(10);
  Check(drain.DecryptAndDecodeVideo(nullptr,&empty)==VC_EOF && notifications==before);
  // The tracker is the only added state shared between callbacks and decoding.
  KeyFailure concurrent;
  std::thread callback([&]{for(int i=0;i<10000;++i)concurrent.Update(a,cdm::kStatusPending);});
  for(int i=0;i<10000;++i) concurrent.Observe(a,cdm::kNoKey,zero);
  callback.join();Check(!concurrent.Failed());
  DRM::STARTUP_FAILURE::enabled=true;
  CWVCencSingleSampleDecrypter recovery;testNow=zero;
  recovery.AddSessionKey(a.data(),a.size(),cdm::kOutputRestricted);
  int beforeRecovery=notifications;recovery.DecryptAndDecodeVideo(nullptr,&p);
  testNow+=KeyFailure::GRACE;
  Check(recovery.DecryptAndDecodeVideo(nullptr,&p)==VC_ERROR && notifications==beforeRecovery);
  DRM::STARTUP_FAILURE::enabled=false;
  std::cout<<checks<<" CDM key failure checks passed\n";
 } catch(const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
}
