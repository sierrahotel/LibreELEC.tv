// SPDX-License-Identifier: GPL-2.0-or-later
// Regression tests against ISA's real Period.cpp and playlist classes.
#include "common/AdaptationSet.h"
#include "common/Period.h"
#include "common/Representation.h"

#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace PLAYLIST;
using Protection = CPeriod::PSSHSet;

static void Require(bool result, const char* message)
{
  if (!result)
    throw std::runtime_error(message);
}

static Protection MakeProtection(CAdaptationSet& adaptation, bool withMetadata = true)
{
  Protection data;
  data.adaptation_set_ = &adaptation;
  data.media_ = Protection::MEDIA_VIDEO;
  data.m_cryptoMode = CryptoMode::AES_CTR;
  if (withMetadata)
  {
    data.pssh_ = {1, 2, 3, 4};
    data.defaultKID_ = "00112233445566778899aabbccddeeff";
  }
  return data;
}

int main()
{
  const std::vector<std::pair<const char*, std::function<void()>>> tests{
    {"eight representations share one known initialization record", []
     {
       CPeriod period;
       CAdaptationSet video(&period);
       const auto protection = MakeProtection(video);
       const auto first = period.InsertPSSHSet(protection);
       for (int i = 1; i < 8; ++i)
         Require(period.InsertPSSHSet(protection) == first, "representation allocated a duplicate record");
       Require(period.GetPSSHSets().size() == 2, "expected reserved entry and one shared record");
       Require(period.GetPSSHSets()[first].m_usageCount == 8, "incorrect reference count");
     }},
    {"missing manifest metadata shares only within its adaptation", []
     {
       CPeriod period;
       CAdaptationSet video(&period);
       const auto protection = MakeProtection(video, false);
       const auto first = period.InsertPSSHSet(protection);
       for (int i = 1; i < 8; ++i)
         Require(period.InsertPSSHSet(protection) == first, "duplicate extraction record");
       Require(period.GetPSSHSets()[first].m_usageCount == 8, "missing-metadata usage count");
     }},
    {"different adaptations retain independent records", []
     {
       CPeriod period;
       CAdaptationSet first(&period), second(&period);
       Require(period.InsertPSSHSet(MakeProtection(first, false)) !=
                   period.InsertPSSHSet(MakeProtection(second, false)),
               "different initialization sources were merged");
     }},
    {"different media types remain separate", []
     {
       CPeriod period;
       CAdaptationSet adaptation(&period);
       auto video = MakeProtection(adaptation), audio = video;
       audio.media_ = Protection::MEDIA_AUDIO;
       Require(period.InsertPSSHSet(video) != period.InsertPSSHSet(audio), "media types merged");
     }},
    {"different key identifiers remain separate", []
     {
       CPeriod period;
       CAdaptationSet adaptation(&period);
       auto first = MakeProtection(adaptation), second = first;
       second.defaultKID_[0] = 'f';
       Require(period.InsertPSSHSet(first) != period.InsertPSSHSet(second), "key IDs merged");
     }},
    {"different initialization metadata remains separate", []
     {
       CPeriod period;
       CAdaptationSet adaptation(&period);
       auto first = MakeProtection(adaptation), second = first;
       second.pssh_.push_back(5);
       Require(period.InsertPSSHSet(first) != period.InsertPSSHSet(second), "PSSH data merged");
     }},
    {"different IVs remain separate", []
     {
       CPeriod period;
       CAdaptationSet adaptation(&period);
       auto first = MakeProtection(adaptation), second = first;
       second.iv = "different-iv";
       Require(period.InsertPSSHSet(first) != period.InsertPSSHSet(second), "IVs merged");
     }},
    {"different encryption modes remain separate", []
     {
       CPeriod period;
       CAdaptationSet adaptation(&period);
       auto first = MakeProtection(adaptation), second = first;
       second.m_cryptoMode = CryptoMode::AES_CBC;
       Require(period.InsertPSSHSet(first) != period.InsertPSSHSet(second), "encryption modes merged");
     }},
    {"URL-based sessions keep the existing independent-record behavior", []
     {
       CPeriod period;
       CAdaptationSet adaptation(&period);
       auto data = MakeProtection(adaptation);
       data.m_licenseUrl = "https://example.invalid/license";
       const auto first = period.InsertPSSHSet(data);
       Require(period.InsertPSSHSet(data) != first, "URL-based session unexpectedly shared");
     }},
    {"URL-based and manifest-based records cannot be merged", []
     {
       CPeriod period;
       CAdaptationSet adaptation(&period);
       auto data = MakeProtection(adaptation);
       data.m_licenseUrl = "https://example.invalid/license";
       const auto first = period.InsertPSSHSet(data);
       data.m_licenseUrl.clear();
       Require(period.InsertPSSHSet(data) != first, "existing URL-based record was reused");
     }},
    {"entry zero remains reserved for unencrypted streams", []
     {
       CPeriod period;
       Protection empty;
       Require(period.InsertPSSHSet(empty) != 0, "reserved entry reused");
       Require(period.GetPSSHSets()[0].m_usageCount == 0, "reserved entry modified");
     }},
    {"shared usage counts release independently without underflow", []
     {
       CPeriod period;
       CAdaptationSet adaptation(&period);
       const auto data = MakeProtection(adaptation);
       const auto first = period.InsertPSSHSet(data);
       const auto second = period.InsertPSSHSet(data);
       period.DecreasePSSHSetUsageCount(first);
       Require(period.GetPSSHSets()[second].m_usageCount == 1, "remaining user lost");
       period.DecreasePSSHSetUsageCount(second);
       period.DecreasePSSHSetUsageCount(second);
       Require(period.GetPSSHSets()[first].m_usageCount == 0, "reference count underflow");
     }},
    {"unused matching record can be reactivated", []
     {
       CPeriod period;
       CAdaptationSet adaptation(&period);
       const auto data = MakeProtection(adaptation);
       const auto first = period.InsertPSSHSet(data);
       period.DecreasePSSHSetUsageCount(first);
       Require(period.InsertPSSHSet(data) == first, "unused slot not reused");
       Require(period.GetPSSHSets()[first].m_usageCount == 1, "reactivation usage count");
     }},
    {"invalid shared record removes every referencing representation", []
     {
       CPeriod period;
       auto adaptation = CAdaptationSet::MakeUniquePtr(&period);
       auto data = MakeProtection(*adaptation);
       const auto shared = period.InsertPSSHSet(data);
       Require(period.InsertPSSHSet(data) == shared, "fixture did not share a record");
       data.defaultKID_[0] = 'f';
       const auto separate = period.InsertPSSHSet(data);
       for (const auto index : {shared, shared, separate})
       {
         auto repr = CRepresentation::MakeUniquePtr(adaptation.get());
         repr->m_psshSetPos = index;
         adaptation->GetRepresentations().push_back(std::move(repr));
       }
       auto* raw = adaptation.get();
       period.AddAdaptationSet(adaptation);
       period.RemovePSSHSet(shared);
       Require(raw->GetRepresentations().size() == 1, "invalid representations survived");
       Require(raw->GetRepresentations()[0]->m_psshSetPos == separate, "unrelated record removed");
     }},
    {"periods retain independent storage", []
     {
       CPeriod first, second;
       CAdaptationSet adaptation;
       const auto data = MakeProtection(adaptation);
       const auto a = first.InsertPSSHSet(data);
       const auto b = second.InsertPSSHSet(data);
       first.DecreasePSSHSetUsageCount(a);
       Require(second.GetPSSHSets()[b].m_usageCount == 1, "period storage shared");
     }},
    {"interleaved distinct records retain the correct identity", []
     {
       CPeriod period;
       CAdaptationSet adaptation(&period);
       auto a = MakeProtection(adaptation), b = a;
       b.defaultKID_[0] = 'f';
       const auto aIndex = period.InsertPSSHSet(a);
       const auto bIndex = period.InsertPSSHSet(b);
       Require(period.InsertPSSHSet(a) == aIndex, "first identity lost");
       Require(period.InsertPSSHSet(b) == bIndex, "second identity lost");
     }},
    {"eight video renditions and two audio tracks need three records", []
     {
       CPeriod period;
       CAdaptationSet video(&period), stereo(&period), alternateAudio(&period);
       for (int i = 0; i < 8; ++i)
         period.InsertPSSHSet(MakeProtection(video, false));
       auto audio = MakeProtection(stereo, false);
       audio.media_ = Protection::MEDIA_AUDIO;
       period.InsertPSSHSet(audio);
       audio.adaptation_set_ = &alternateAudio;
       period.InsertPSSHSet(audio);
       Require(period.GetPSSHSets().size() == 4, "redundant startup records remain");
       Require(period.GetPSSHSets()[1].m_usageCount == 8, "video users not retained");
     }}
  };

  int failed = 0;
  for (const auto& test : tests)
  {
    try
    {
      test.second();
      std::cout << "PASS " << test.first << '\n';
    }
    catch (const std::exception& error)
    {
      ++failed;
      std::cerr << "FAIL " << test.first << ": " << error.what() << '\n';
    }
  }
  std::cout << tests.size() - failed << '/' << tests.size() << " passed\n";
  return failed ? 1 : 0;
}
