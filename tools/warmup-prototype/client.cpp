// Native transport proof, not an ISA or Kodi patch. Uses the same libcurl
// easy_reset/pool lifetime pattern as Kodi's DllLibCurlGlobal.
#include <curl/curl.h>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <chrono>

struct Easy
{
  CURL* p{curl_easy_init()};
  ~Easy() { if (p) curl_easy_cleanup(p); }
};

struct Multi
{
  CURLM* p{curl_multi_init()};
  ~Multi() { if (p) curl_multi_cleanup(p); }
};

static CURLcode perform(CURLM* pool, CURL* easy)
{
  // Kodi borrows an easy/multi pair, removes the transfer, resets options and
  // later re-adds the easy handle. Keep the multi connection cache throughout.
  if (!pool || curl_multi_add_handle(pool, easy) != CURLM_OK) return CURLE_FAILED_INIT;
  int running{0};
  auto status = curl_multi_perform(pool, &running);
  while (status == CURLM_OK && running)
  {
    status = curl_multi_poll(pool, nullptr, 0, 100, nullptr);
    if (status == CURLM_OK) status = curl_multi_perform(pool, &running);
  }
  CURLcode result{CURLE_FAILED_INIT};
  int remaining{0};
  while (auto* message = curl_multi_info_read(pool, &remaining))
    if (message->msg == CURLMSG_DONE && message->easy_handle == easy)
      result = message->data.result;
  curl_multi_remove_handle(pool, easy);
  return result;
}

struct Headers
{
  curl_slist* p{nullptr};
  void add(const std::string& value) { p = curl_slist_append(p, value.c_str()); }
  ~Headers() { curl_slist_free_all(p); }
};

static size_t collect(char* data, size_t size, size_t count, void* output)
{
  const auto bytes = size * count;
  auto& text = *static_cast<std::string*>(output);
  if (text.size() + bytes > 65536) return 0;
  text.append(data, bytes);
  return bytes;
}

struct Control
{
  std::string url, secret;
  bool post(const std::string& path, const std::string& body, std::string* output = nullptr)
  {
    Easy easy;
    Headers headers;
    const bool production = std::getenv("WARMUP_PRODUCTION");
    headers.add(std::string(production ? "X-Broker-Control: " : "X-Warmup-Control: ") + secret);
    headers.add("Content-Type: application/x-www-form-urlencoded");
    std::string text;
    const auto target = url + (production ? "/warmup/v1" : "") + path;
    curl_easy_setopt(easy.p, CURLOPT_URL, target.c_str());
    curl_easy_setopt(easy.p, CURLOPT_PROXY, "");
    curl_easy_setopt(easy.p, CURLOPT_HTTPHEADER, headers.p);
    curl_easy_setopt(easy.p, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(easy.p, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
    curl_easy_setopt(easy.p, CURLOPT_TIMEOUT_MS, 500L);
    curl_easy_setopt(easy.p, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(easy.p, CURLOPT_WRITEFUNCTION, collect);
    curl_easy_setopt(easy.p, CURLOPT_WRITEDATA, &text);
    const auto code = curl_easy_perform(easy.p);
    long status{0};
    curl_easy_getinfo(easy.p, CURLINFO_RESPONSE_CODE, &status);
    if (output) *output = text;
    return code == CURLE_OK && status == 200;
  }
};

struct Attempt
{
  Control* control;
  std::string ticket, mode;
  // One process/ticket in this experiment. Broker tests exercise successive IDs.
  std::string id{"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"};
  long warmPort{0}, port{0};
  bool acknowledged{false};
  bool bodyCancelled{false};
  std::string ownership() const { return "ticket=" + ticket + "&attempt=" + id; }
};

static int beforeRequest(void* opaque, char*, char*, int, int localPort)
{
  auto& attempt = *static_cast<Attempt*>(opaque);
  attempt.port = localPort;
  // Never promote an unrelated new connection if libcurl declined reuse.
  if (attempt.port != attempt.warmPort) return CURL_PREREQFUNC_ABORT;
  attempt.acknowledged = attempt.control->post("/promote", attempt.ownership() +
      "&source_port=" + std::to_string(localPort));
  if (!attempt.acknowledged) return CURL_PREREQFUNC_ABORT;
  if (attempt.mode == "client_disappear")
    std::_Exit(0); // Simulate process loss: no cancellation or curl cleanup.
  if (attempt.mode == "cancel_after_promote")
  {
    attempt.control->post("/cancel", attempt.ownership());
    return CURL_PREREQFUNC_ABORT;
  }
  return CURL_PREREQFUNC_OK;
}

static size_t body(char*, size_t size, size_t count, void* opaque)
{
  auto& attempt = *static_cast<Attempt*>(opaque);
  if (attempt.mode == "cancel_on_body")
  {
    attempt.bodyCancelled = true;
    attempt.control->post("/cancel", attempt.ownership());
    return 0;
  }
  return size * count;
}

static void configure(CURL* easy, const std::string& url, const std::string& proxy,
                      const std::string& ca)
{
  curl_easy_setopt(easy, CURLOPT_URL, url.c_str());
  curl_easy_setopt(easy, CURLOPT_PROXY, proxy.c_str());
  curl_easy_setopt(easy, CURLOPT_NOPROXY, ""); // Exercise CONNECT even on loopback.
  curl_easy_setopt(easy, CURLOPT_CAINFO, ca.c_str());
  curl_easy_setopt(easy, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
  curl_easy_setopt(easy, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(easy, CURLOPT_TIMEOUT_MS, 3000L);
  curl_easy_setopt(easy, CURLOPT_HEADEROPT, CURLHEADER_SEPARATE);
}

int main(int argc, char** argv)
{
  if (argc != 7)
  {
    std::cerr << "usage: client CONTROL_ORIGIN PROXY_ORIGIN HTTPS_URL CA_FILE MODE ROUTE\n";
    return 2;
  }
  const char* secret = std::getenv("WARMUP_CONTROL_TOKEN");
  if (!secret || std::string(secret).size() < 24) return 2;
  curl_global_init(CURL_GLOBAL_DEFAULT);
  int exitCode{0};
  try
  {
    Control control{argv[1], secret};
    const std::string url{argv[3]}, proxy{argv[2]}, ca{argv[4]}, mode{argv[5]};
    auto parsed = curl_url();
    char *host{nullptr}, *port{nullptr};
    if (!parsed || curl_url_set(parsed, CURLUPART_URL, url.c_str(), 0) != CURLUE_OK ||
        curl_url_get(parsed, CURLUPART_HOST, &host, 0) != CURLUE_OK ||
        curl_url_get(parsed, CURLUPART_PORT, &port, CURLU_DEFAULT_PORT) != CURLUE_OK)
      throw std::runtime_error("invalid URL");
    const auto destination = "host=" + std::string(host) + "&port=" + port + "&route=" + argv[6];
    curl_free(host); curl_free(port); curl_url_cleanup(parsed);
    std::string reply;
    if (!control.post("/ticket", destination, &reply) || reply.rfind("ticket=", 0) != 0)
      throw std::runtime_error("ticket refused");
    const auto ticket = reply.substr(7, reply.find('\n') - 7);
    Attempt attempt{&control, ticket, mode};
    Multi pool;
    Easy transfer;
    Headers headers;
    headers.add("X-Broker-Warmup: " + ticket);
    configure(transfer.p, url, proxy, ca);
    curl_easy_setopt(transfer.p, CURLOPT_PROXYHEADER, headers.p);
    curl_easy_setopt(transfer.p, CURLOPT_NOBODY, 1L);
    auto code = perform(pool.p, transfer.p);
    long warmStatus{0}, warmConnects{0};
    curl_easy_getinfo(transfer.p, CURLINFO_RESPONSE_CODE, &warmStatus);
    curl_easy_getinfo(transfer.p, CURLINFO_NUM_CONNECTS, &warmConnects);
    curl_easy_getinfo(transfer.p, CURLINFO_LOCAL_PORT, &attempt.warmPort);
    if (code != CURLE_OK || warmStatus != 200)
    {
      control.post("/cancel", "ticket=" + ticket);
      throw std::runtime_error("warm request failed");
    }
    if (mode == "cancel_before")
    {
      control.post("/cancel", "ticket=" + ticket);
      std::cout << "{\"cancelled_before\":true,\"warm_connects\":" << warmConnects << "}\n";
    }
    else
    {
      // Like Kodi's easy_release: reset options, retain the connection cache.
      curl_easy_reset(transfer.p);
      configure(transfer.p, url, proxy, ca);
      // No warmup header on the foreground request. The old CONNECT is reused.
      curl_easy_setopt(transfer.p, CURLOPT_PREREQFUNCTION, beforeRequest);
      curl_easy_setopt(transfer.p, CURLOPT_PREREQDATA, &attempt);
      curl_easy_setopt(transfer.p, CURLOPT_WRITEFUNCTION, body);
      curl_easy_setopt(transfer.p, CURLOPT_WRITEDATA, &attempt);
      curl_easy_setopt(transfer.p, CURLOPT_TIMEOUT_MS, 500L);
      code = perform(pool.p, transfer.p);
      long status{0}, connects{0};
      curl_easy_getinfo(transfer.p, CURLINFO_RESPONSE_CODE, &status);
      curl_easy_getinfo(transfer.p, CURLINFO_NUM_CONNECTS, &connects);
      const bool transferred = code == CURLE_OK && status == 200 && attempt.acknowledged;
      bool committed{false};
      if (transferred)
      {
        committed = control.post(std::getenv("WARMUP_PRODUCTION") ? "/complete" : "/commit", attempt.ownership());
        if (!committed || mode == "failure_after_commit")
          control.post("/cancel", attempt.ownership());
        else if (!std::getenv("WARMUP_PRODUCTION"))
          control.post("/release", attempt.ownership());
      }
      else
      {
        // Covers an accepted promotion whose acknowledgement was lost too.
        control.post("/cancel", attempt.ownership());
      }
      std::cout << "{\"curl_code\":" << code << ",\"status\":" << status
                << ",\"warm_port\":" << attempt.warmPort << ",\"foreground_port\":" << attempt.port
                << ",\"warm_connects\":" << warmConnects << ",\"foreground_connects\":" << connects
                << ",\"acknowledged\":" << (attempt.acknowledged ? "true" : "false")
                << ",\"committed\":" << (committed ? "true" : "false")
                << ",\"reused\":" << ((transferred && connects == 0 && attempt.port == attempt.warmPort) ? "true" : "false")
                << "}\n";
      if (mode == "success" && (!transferred || !committed || connects != 0)) exitCode = 1;
    }
  }
  catch (const std::exception& error)
  {
    std::cerr << error.what() << '\n'; // Never print bearer tickets or URLs.
    exitCode = 1;
  }
  curl_global_cleanup();
  return exitCode;
}
