// SPDX-License-Identifier: GPL-2.0-or-later
// Real diagnostic helper, constructor and factory bodies are inserted by runner.
#include "decrypters/widevine/LicenseFailure.h"
#include "decrypters/widevine/LicenseTrace.h"
#include <filesystem>
#include <fstream>
#include <sys/stat.h>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <map>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace DRM::LICENSE_FAILURE;
int cases = 0;
void Check(bool value, const char* name = nullptr) {
  ++cases;
  if (!value) throw std::runtime_error(name ? std::string(name) : "case " + std::to_string(cases));
}
bool diagnostic = false, internalCookies = false, successful = true, delayed = false;
int httpStatus = 200, notifications = 0, closes = 0;
std::vector<std::string> logs;
std::string message;
constexpr int LOGERROR = 1, LOGDEBUG = 2, QUEUE_ERROR = 1;
namespace LOG {
template<typename... Args> void Log(int, const char* format, Args... args) {
  char text[2048]; std::snprintf(text, sizeof(text), format, args...); logs.emplace_back(text);
}
template<typename... Args> void LogF(int level, const char* format, Args... args) { Log(level, format, args...); }
}
namespace CURL {
enum class ReadStatus { ERROR, CHUNK_READ, IS_EOF };
struct CUrl {
  std::string body, type = "application/json";
  unsigned reads = 0;
  size_t capacity = 0, offset = 0;
  bool zeroProgress = false;
  bool fail = false, explode = false;
  ReadStatus ReadChunk(void* dst, size_t cap, size_t& count) {
    ++reads; capacity = cap;
    if (explode) throw std::runtime_error("secret-exception-text");
    if (fail) return ReadStatus::ERROR;
    if (zeroProgress) return ReadStatus::CHUNK_READ;
    count = std::min(cap, body.size() - offset); std::memcpy(dst, body.data() + offset, count);
    offset += count;
    return count ? ReadStatus::CHUNK_READ : ReadStatus::IS_EOF;
  }
  std::string GetResponseHeader(const char*) { return type; }
  std::vector<std::string> GetResponseHeaders(const char* name) {
    if (std::string(name) == "set-cookie") return {"cookie-secret=1", "cookie-secret-2=2"};
    return std::string(name) == "content-type" ? std::vector<std::string>{type} : std::vector<std::string>{};
  }
  std::string GetEffectiveUrl() { return "https://secret-url/?token=private-token"; }
};
}
struct Settings { bool IsDebugLicenseFailures() const { return diagnostic; } bool IsDebugLicense() const { return false; } };
struct Config { bool internalCookies; };
struct Props { Config GetConfig() { return {internalCookies}; } };
struct CSrvBroker { static Settings GetSettings() { return {}; } static Props GetKodiProps() { return {}; } };
// PRODUCTION_REPORT
// PRODUCTION_CAPTURE

namespace DRM::STARTUP_FAILURE { inline bool enabled=false; inline bool Report(const char*, int = 0) { return enabled; } }
namespace kodi {
namespace addon { std::string GetLocalizedString(int) { return "DRM licence rejected (HTTP {status})"; } }
void QueueNotification(int, const std::string&, const std::string& text) { ++notifications; message = text; }
}
struct StringUtils {
  static void Replace(std::string& text, const std::string& old, const std::string& value) {
    const auto pos = text.find(old); if (pos != std::string::npos) text.replace(pos, old.size(), value);
  }
};
using AP4_UI16 = uint16_t;
enum class CryptoMode { AES_CTR };
namespace cdm { enum class SessionType { kTemporary }; enum class InitDataType { kCenc }; }
struct Buffer {
  size_t length = 0;
  size_t GetDataSize() const { return length; }
};
class CWVCencSingleSampleDecrypter;
struct FakeCdm {
  CWVCencSingleSampleDecrypter* target = nullptr;
  void CreateSessionAndGenerateRequest(int, cdm::SessionType, cdm::InitDataType, const uint8_t*, uint32_t);
};
struct CWVCdmAdapter {
  FakeCdm cdm;
  void insertssd(CWVCencSingleSampleDecrypter* target) { cdm.target = target; }
  FakeCdm* GetCdmAdapter() { return &cdm; }
};
struct CWVDecrypter;
using Adaptive_CencSingleSampleDecrypter = CWVCencSingleSampleDecrypter;
namespace UTILS::FILESYS {
std::string PathCombine(const std::string&, const char*) { return ""; }
void SaveFile(const std::string&, const std::string&, bool) {}
}
using namespace UTILS;
class CWVCencSingleSampleDecrypter {
public:
  CWVCencSingleSampleDecrypter(CWVCdmAdapter&, std::vector<uint8_t>&,
                             const std::vector<uint8_t>&, bool, CryptoMode, CWVDecrypter*);
  void SetParentIsOwner(bool) {}
  void CloseSessionId() { ++closes; m_strSession.clear(); }
  const char* GetSessionId() { return m_strSession.empty() ? nullptr : m_strSession.c_str(); }
  int GetLicenseHttpFailureStatus() const { return m_licenseHttpFailureStatus; }
  bool SendSessionMessage() {
    m_challenge.length = 0;
    // The actual HTTP branch from the production request follows.
    int statusCode = httpStatus;
    CURL::CUrl file;
    const bool serverCertRequest = false;
    HeaderPresence headerPresence;
    DRM::LICENSE_TRACE::Capture trace;
    // PRODUCTION_HTTP_FAILURE
    return successful;
  }
  CWVCdmAdapter& m_wvCdmAdapter;
  std::vector<uint8_t> m_pssh;
  AP4_UI16 m_hdcpVersion;
  int m_hdcpLimit, m_resolutionLimit, m_promiseId;
  bool m_isDrained;
  std::vector<uint8_t> m_defaultKeyId;
  CryptoMode m_EncryptionMode;
  CWVDecrypter* m_host;
  std::string m_strSession;
  Buffer m_challenge;
  int m_licenseHttpFailureStatus = 0;
};
void FakeCdm::CreateSessionAndGenerateRequest(int, cdm::SessionType, cdm::InitDataType, const uint8_t*, uint32_t) {
  target->m_strSession = "session-not-a-license";
  target->m_challenge.length = delayed ? 0 : 16;
}
struct CWVDecrypter {
  CWVCdmAdapter* m_WVCdmAdapter;
  std::string GetLibraryPath() { return ""; }
  Adaptive_CencSingleSampleDecrypter* CreateSingleSampleDecrypter(
      std::vector<uint8_t>&, std::string_view, const std::vector<uint8_t>&,
      std::string_view, bool, CryptoMode);
};
// PRODUCTION_CONSTRUCTOR
// PRODUCTION_FACTORY

int main() {
  try {
    const auto safe = DescribeBody(R"({"error":{"errorCode":6007,"message":"License denied for bearer secret-JWT https://host/?token=secret"}})", "application/json");
    Check(safe.find("server_code=6007") != std::string::npos);
    Check(safe.find("category=denied") != std::string::npos);
    Check(safe.find("secret") == std::string::npos && safe.find("https:") == std::string::npos);
    Check(DescribeBody(R"({"code":"secret-token","message":"invalid token: secret"})", "application/json").find("server_code=omitted category=invalid_token") != std::string::npos);
    Check(DescribeBody(R"({"code":"123456789"})", "application/json").find("server_code=omitted") != std::string::npos);
    Check(DescribeBody(R"({"code":"1234"})", "application/json").find("server_code=1234") != std::string::npos);
    Check(DescribeBody("secret", "application/octet-stream").find("binary_or_unknown") != std::string::npos);
    Check(DescribeBody("Bearer secret request denied", "text/plain").find("category=denied") != std::string::npos);
    Check(DescribeBody("{bad secret", "application/json").find("unparseable_json") != std::string::npos);
    Check(DescribeBody("", "application/json").find("body_format=empty") != std::string::npos);
    Check(DescribeBody(std::string(5000, '['), "application/json").find("unparseable_json") != std::string::npos);
    HeaderPresence headers; headers.Add("Content-Type"); headers.Add("Authorization"); headers.Add("X-Private-Secret");
    Check(headers.Describe().find("authorization=present") != std::string::npos);
    Check(headers.Describe().find("user_agent=not_explicit") != std::string::npos);
    Check(headers.Describe().find("Private") == std::string::npos);
    CURL::CUrl file; file.body = R"({"code":6007,"message":"denied secret"})";
    ReportLicenseHttpFailure(file, 403, false, headers);
    Check(file.reads == 0 && logs.empty());
    diagnostic = true;
    ReportLicenseHttpFailure(file, 403, false, headers);
    Check(file.reads == 1 && file.capacity == 4096);
    Check(logs.back().find("phase=license http=403") != std::string::npos);
    Check(logs.back().find("secret") == std::string::npos);
    file.body.assign(9000, 'x'); ReportLicenseHttpFailure(file, 403, true, headers);
    Check(logs.back().find("bytes=4096 limit_reached=1") != std::string::npos);
    Check(logs.back().find("phase=certificate") != std::string::npos);
    const auto reads = file.reads; ReportLicenseHttpFailure(file, -1, false, headers);
    Check(file.reads == reads);
    file.fail = true; ReportLicenseHttpFailure(file, 403, false, headers);
    Check(logs.back().find("read_error=1") != std::string::npos);
    file.explode = true; ReportLicenseHttpFailure(file, 403, false, headers);
    Check(logs.back().find("secret") == std::string::npos);
    diagnostic = false;
    CWVCdmAdapter adapter; CWVDecrypter factory{&adapter};
    std::vector<uint8_t> pssh{0,0,0,0,'p','s','s','h'}, kid;
    for (int status : {400, 401, 403, 404, 429, 500}) {
      httpStatus = status; const int before = notifications, closeBefore = closes;
      auto* result = factory.CreateSingleSampleDecrypter(pssh, "", kid, "", false, CryptoMode::AES_CTR);
      Check(!result && notifications == before + 1 && closes == closeBefore + 1, "initial_http_rejection");
      Check(message.find(std::to_string(status)) != std::string::npos);
    }
    httpStatus = 200; const int before = notifications, closeBefore = closes;
    auto* result = factory.CreateSingleSampleDecrypter(pssh, "", kid, "", false, CryptoMode::AES_CTR);
    Check(result && notifications == before && closes == closeBefore); delete result;
    delayed = true;
    result = factory.CreateSingleSampleDecrypter(pssh, "", kid, "", false, CryptoMode::AES_CTR);
    Check(result && notifications == before && closes == closeBefore); delete result;
    delayed = false; httpStatus = 403;
    result = factory.CreateSingleSampleDecrypter(pssh, "", kid, "", true, CryptoMode::AES_CTR);
    Check(result && notifications == before && closes == closeBefore); delete result;
    // A failed exchange during renewal does not execute constructor cleanup.
    httpStatus = 200;
    result = factory.CreateSingleSampleDecrypter(pssh, "", kid, "", false, CryptoMode::AES_CTR);
    httpStatus = 403; Check(!result->SendSessionMessage());
    Check(result->GetSessionId() && notifications == before && closes == closeBefore); delete result;

    // Exercise the production private writer and error-body reader with real
    // local files. No provider or CDM is contacted.
    namespace fs = std::filesystem;
    std::string dirPattern = (fs::temp_directory_path()/"isa-trace-test-XXXXXX").string();
    std::vector<char> dirName(dirPattern.begin(), dirPattern.end()); dirName.push_back(0);
    const char* made = mkdtemp(dirName.data()); Check(made != nullptr);
    const fs::path root(made);
    struct Cleanup { fs::path path; ~Cleanup() { fs::remove_all(path); } } cleanup{root};
    auto readFile = [](const fs::path& path) {
      std::ifstream in(path, std::ios::binary);
      return std::string(std::istreambuf_iterator<char>(in), {});
    };
    auto jsonFile = [&](const fs::path& path) {
      rapidjson::Document doc;
      const auto text = readFile(path); doc.Parse(text.data(), text.size());
      Check(!doc.HasParseError() && doc.IsObject()); return doc;
    };
    const std::string binary("req\0\xff\n", 6);
    const DRM::LICENSE_TRACE::Headers requestHeaders{{"Authorization", "Bearer private-token"},
        {"Origin", "https://private.example"}, {"Expect", ""}};
    DRM::LICENSE_TRACE::Capture disabled;
    CURL::CUrl noTrace; noTrace.body = "private body";
    diagnostic = false;
    CaptureLicenseHttpFailure(disabled, noTrace, 403, false, headers);
    Check(noTrace.reads == 0 && fs::is_empty(root), "disabled_no_reads_or_files");
    DRM::LICENSE_TRACE::Capture trace;
    Check(trace.Start(root.string(), "https://license/?token=private-token", requestHeaders,
          binary, false, true, "Kodi default"));
    const fs::path path(trace.Path());
    Check(!fs::exists(path/"response.json"), "request_saved_before_response");
    Check(readFile(path/"request.body") == binary, "binary_request_exact");
    auto request = jsonFile(path/"request.json");
    Check(std::string(request["method"].GetString()) == "POST");
    Check(request["body_bytes"].GetUint64() == binary.size());
    Check(std::string(request["prepared_url"].GetString()).find("private-token") != std::string::npos);
    Check(std::string(request["headers"][0]["value"].GetString()) == "Bearer private-token");
    Check(request["internal_cookies_enabled"].GetBool());
    struct stat mode{}; Check(stat(path.c_str(), &mode) == 0 && (mode.st_mode & 0777) == 0700);
    Check(stat((path/"request.json").c_str(), &mode) == 0 && (mode.st_mode & 0777) == 0600);
    Check(stat((path/"request.body").c_str(), &mode) == 0 && (mode.st_mode & 0777) == 0600);
    CURL::CUrl rejected; rejected.body = std::string("{\"error\":\"private-token\"}\0\xff", 27);
    diagnostic = true;
    CaptureLicenseHttpFailure(trace, rejected, 403, false, headers);
    Check(readFile(path/"response.body") == rejected.body, "binary_error_response_exact");
    Check(rejected.offset == rejected.body.size() && rejected.reads == 2, "single_shared_response_read");
    auto response = jsonFile(path/"response.json");
    Check(response["http_status"].GetInt() == 403 && response["eof_observed"].GetBool());
    Check(!response["read_error"].GetBool() && !response["body_limit_reached"].GetBool());
    Check(response["headers"].Size() == 3, "duplicate_cookie_headers_preserved");
    Check(stat((path/"response.body").c_str(), &mode) == 0 && (mode.st_mode & 0777) == 0600);
    Check(!trace.Finish(rejected, 403, "must-not-overwrite", false, false, true));
    Check(readFile(path/"response.body") == rejected.body, "no_overwrite");
    DRM::LICENSE_TRACE::Capture second;
    Check(second.Start(root.string(), "other", {}, "", true, false, ""));
    Check(second.Path() != trace.Path(), "unique_exchange_directories");
    auto secondReq = jsonFile(fs::path(second.Path())/"request.json");
    Check(std::string(secondReq["method"].GetString()) == "GET" &&
          std::string(secondReq["phase"].GetString()) == "certificate");
    CURL::CUrl large; large.body.assign(DRM::LICENSE_TRACE::BODY_LIMIT + 100, 's');
    CaptureLicenseHttpFailure(second, large, 500, true, headers);
    Check(large.offset == DRM::LICENSE_TRACE::BODY_LIMIT && large.reads == 64, "bounded_error_read");
    response = jsonFile(fs::path(second.Path())/"response.json");
    Check(response["body_limit_reached"].GetBool() && !response["eof_observed"].GetBool());
    Check(fs::file_size(fs::path(second.Path())/"response.body") == DRM::LICENSE_TRACE::BODY_LIMIT);
    for (int failure : {0, 1, 2, 3}) {
      DRM::LICENSE_TRACE::Capture bad;
      Check(bad.Start(root.string(), "url", {}, "", false, false, ""));
      CURL::CUrl error; error.fail = failure == 0; error.explode = failure == 1;
      error.zeroProgress = failure == 2;
      CaptureLicenseHttpFailure(bad, error, failure == 3 ? -1 : 403, false, headers);
      auto result = jsonFile(fs::path(bad.Path())/"response.json");
      Check(result["read_error"].GetBool() && !result["eof_observed"].GetBool());
      Check(error.reads == (failure == 3 ? 0 : 1), "failure_reader_terminates");
    }
    DRM::LICENSE_TRACE::Capture failedWrite;
    Check(!failedWrite.Start("https://remote", "url", {}, "", false, false, ""));
    Check(!failedWrite.Start((root/"missing"/"directory").string(), "url", {}, "", false, false, ""));
    Check(!failedWrite.Active());
    DRM::LICENSE_TRACE::Capture diskFailure;
    Check(diskFailure.Start(root.string(), "url", {}, "", false, false, ""));
    fs::create_directory(fs::path(diskFailure.Path())/"response.body");
    const auto beforeLogs = logs.size();
    CURL::CUrl diskResponse; diskResponse.body = "private-token";
    CaptureLicenseHttpFailure(diskFailure, diskResponse, 403, false, headers);
    Check(logs.size() == beforeLogs + 2 && logs[beforeLogs].find("incomplete") != std::string::npos);
    DRM::LICENSE_TRACE::Capture success;
    Check(success.Start(root.string(), "url", {}, binary, false, false, ""));
    CURL::CUrl ok;
    Check(success.Finish(ok, 200, binary, false, false, true));
    Check(ok.reads == 0 && readFile(fs::path(success.Path())/"response.body") == binary,
          "success_trace_does_not_read_or_transform");
    DRM::LICENSE_TRACE::Capture oversize;
    Check(oversize.Start(root.string(), "url", {}, large.body, false, false, ""));
    auto oversizeReq = jsonFile(fs::path(oversize.Path())/"request.json");
    Check(oversizeReq["body_limit_reached"].GetBool() &&
          fs::file_size(fs::path(oversize.Path())/"request.body") == DRM::LICENSE_TRACE::BODY_LIMIT);
    Check(oversize.Finish(ok, 200, large.body, false, false, true));
    response = jsonFile(fs::path(oversize.Path())/"response.json");
    Check(response["body_limit_reached"].GetBool());
    for (const auto& log : logs)
      Check(log.find("private-token") == std::string::npos &&
            log.find("cookie-secret") == std::string::npos &&
            log.find("secret-url") == std::string::npos &&
            log.find("secret-exception") == std::string::npos, "no_raw_trace_in_log");

    DRM::STARTUP_FAILURE::enabled=true;httpStatus=403;
    int recoveryNotifications=notifications;
    auto* rejectedRecovery=factory.CreateSingleSampleDecrypter(pssh,"",kid,"",false,CryptoMode::AES_CTR);
    Check(!rejectedRecovery && notifications==recoveryNotifications, "opt_in_recovery_defers_http_notification");
    DRM::STARTUP_FAILURE::enabled=false;
    std::cout << cases << " license diagnostic/initialisation checks passed\n";
  } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
