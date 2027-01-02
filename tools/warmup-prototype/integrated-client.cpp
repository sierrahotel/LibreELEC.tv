/* SPDX-License-Identifier: GPL-2.0-or-later */
// Tests the exact helper compiled into the Kodi patch, not a second protocol implementation.
#include "BrokerWarmup.h"
#include <curl/curl.h>
#include <cstdlib>
#include <iostream>
#include <string>
#include <fstream>
#include <thread>

static CURLcode Perform(CURLM* pool, CURL* easy)
{
  if (curl_multi_add_handle(pool, easy) != CURLM_OK) return CURLE_FAILED_INIT;
  int running{0};
  auto status = curl_multi_perform(pool, &running);
  while (status == CURLM_OK && running)
  {
    status = curl_multi_poll(pool, nullptr, 0, 100, nullptr);
    if (status == CURLM_OK) status = curl_multi_perform(pool, &running);
  }
  CURLcode result{CURLE_FAILED_INIT};
  int remaining;
  while (auto* message = curl_multi_info_read(pool, &remaining))
    if (message->msg == CURLMSG_DONE && message->easy_handle == easy) result = message->data.result;
  curl_multi_remove_handle(pool, easy);
  return result;
}

static void Configure(CURL* easy, const char* url, const char* proxy, const char* ca)
{
  curl_easy_setopt(easy, CURLOPT_URL, url);
  curl_easy_setopt(easy, CURLOPT_PROXY, proxy);
  curl_easy_setopt(easy, CURLOPT_NOPROXY, "");
  curl_easy_setopt(easy, CURLOPT_CAINFO, ca);
  curl_easy_setopt(easy, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(easy, CURLOPT_TIMEOUT_MS, 500L);
}

struct Body
{
  XFILE::CBrokerWarmup* helper;
  CURL* easy;
  bool cancel;
};

static size_t Consume(char*, size_t size, size_t count, void* opaque)
{
  auto& body = *static_cast<Body*>(opaque);
  if (body.cancel) { body.helper->Abort(body.easy); return 0; }
  return size * count;
}

int main(int argc, char** argv)
{
  if (argc != 7 || !std::getenv("WARMUP_CONTROL_TOKEN")) return 2;
  curl_global_init(CURL_GLOBAL_DEFAULT);
  int exitCode{0};
  {
    auto* pool = curl_multi_init();
    auto* easy = curl_easy_init();
    const char* seconds = std::getenv("WARMUP_PREPARE_SECONDS");
    XFILE::CBrokerWarmup helper(argv[1], std::getenv("WARMUP_CONTROL_TOKEN"), argv[6],
                               {}, seconds ? std::atoi(seconds) : 0, {},
                               [](const std::string& event) { std::cerr << "[broker-warmup-native] " << event << "\n"; });
    const std::string mode{argv[5]};
    Configure(easy, argv[3], argv[2], argv[4]);
    if (!helper.Prepare(easy, argv[3], std::getenv("WARMUP_ORIGIN") != nullptr)) return 3;
    if (std::getenv("WARMUP_TEST_SHORT_TIMEOUT")) curl_easy_setopt(easy, CURLOPT_TIMEOUT_MS, 100L);
    auto code = Perform(pool, easy);
    const bool prepared = helper.Finish(easy, code);
    if (mode == "prepare_failure")
    {
      helper.Abort(easy);
      curl_easy_cleanup(easy);
      curl_multi_cleanup(pool);
      std::cout << "{\"prepared\":" << (prepared ? "true" : "false") << "}\n";
      return prepared ? 1 : 0;
    }
    if (!prepared) return 4;
    if (const char* gate = std::getenv("WARMUP_RELEASE_PATH"))
      for (int i=0; i<500 && !std::ifstream(gate).good(); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    long warmPort{0}, warmConnects{0};
    curl_easy_getinfo(easy, CURLINFO_LOCAL_PORT, &warmPort);
    curl_easy_getinfo(easy, CURLINFO_NUM_CONNECTS, &warmConnects);
    if (mode == "cancel_before")
    {
      helper.Abort(easy);
      std::cout << "{\"cancelled_before\":true}\n";
    }
    else
    {
      curl_easy_reset(easy);
      Configure(easy, argv[3], argv[2], argv[4]);
      const bool post = std::getenv("WARMUP_FOREGROUND_POST") != nullptr;
      curl_slist* foregroundHeaders{nullptr};
      if (post)
      {
        curl_easy_setopt(easy, CURLOPT_POSTFIELDS, "test=foreground-only");
        foregroundHeaders = curl_slist_append(nullptr, "Authorization: Bearer foreground-test");
        curl_easy_setopt(easy, CURLOPT_HTTPHEADER, foregroundHeaders);
      }
      helper.Arm(easy, !post);
      Body body{&helper, easy, mode == "cancel_on_body"};
      curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, Consume);
      curl_easy_setopt(easy, CURLOPT_WRITEDATA, &body);
      if (mode == "cancel_after_promote" || mode == "client_disappear")
      {
        if (!helper.Promote(static_cast<int>(warmPort))) return 5;
        if (mode == "client_disappear") std::_Exit(0);
        helper.Abort(easy);
        code = CURLE_ABORTED_BY_CALLBACK;
      }
      else code = Perform(pool, easy);
      if (foregroundHeaders)
      {
        curl_easy_setopt(easy, CURLOPT_HTTPHEADER, nullptr);
        curl_slist_free_all(foregroundHeaders);
      }
      long status{0}, connects{0}, port{0};
      curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &status);
      curl_easy_getinfo(easy, CURLINFO_NUM_CONNECTS, &connects);
      curl_easy_getinfo(easy, CURLINFO_LOCAL_PORT, &port);
      const bool committed = helper.Active() && helper.Finish(easy, code);
      const bool reused = committed && helper.Acknowledged() && port == warmPort && connects == 0;
      bool coldFallback{false}, repeated{false};
      if (mode == "fallback" && helper.RetryCold())
      {
        // The same fallback sequence as CCurlFile::Open: dispose BOTH caches.
        curl_easy_cleanup(easy);
        curl_multi_cleanup(pool);
        pool = curl_multi_init();
        easy = curl_easy_init();
        Configure(easy, argv[3], argv[2], argv[4]);
        curl_easy_setopt(easy, CURLOPT_FOLLOWLOCATION, 1L);
        body.easy = easy;
        curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, Consume);
        curl_easy_setopt(easy, CURLOPT_WRITEDATA, &body);
        code = Perform(pool, easy);
        curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &status);
        coldFallback = code == CURLE_OK && status == 200;
      }
      if (mode == "repeat" && committed)
      {
        curl_easy_reset(easy);
        Configure(easy, argv[3], argv[2], argv[4]);
        curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, Consume);
        curl_easy_setopt(easy, CURLOPT_WRITEDATA, &body);
        code = Perform(pool, easy);
        long nextPort{0}, nextConnects{0};
        curl_easy_getinfo(easy, CURLINFO_LOCAL_PORT, &nextPort);
        curl_easy_getinfo(easy, CURLINFO_NUM_CONNECTS, &nextConnects);
        repeated = code == CURLE_OK && nextPort == warmPort && nextConnects == 0;
      }
      std::cout << "{\"curl_code\":" << code << ",\"status\":" << status
                << ",\"warm_port\":" << warmPort << ",\"foreground_port\":" << port
                << ",\"warm_connects\":" << warmConnects << ",\"foreground_connects\":" << connects
                << ",\"acknowledged\":" << (helper.Acknowledged() ? "true" : "false")
                << ",\"committed\":" << (committed ? "true" : "false")
                << ",\"cold_fallback\":" << (coldFallback ? "true" : "false")
                << ",\"repeated\":" << (repeated ? "true" : "false")
                << ",\"ordinary\":" << (helper.Ordinary() ? "true" : "false")
                << ",\"reused\":" << (reused ? "true" : "false") << "}\n";
      if (mode == "success" && !reused) exitCode = 1;
      if (mode == "fallback" && !coldFallback && !(helper.Ordinary() && committed)) exitCode = 1;
      if (mode == "repeat" && !repeated) exitCode = 1;
    }
    curl_easy_cleanup(easy);
    curl_multi_cleanup(pool);
  }
  curl_global_cleanup();
  return exitCode;
}
