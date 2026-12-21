#include "http/winhttp_client.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>

#include <array>
#include <cstring>
#include <string>

namespace hmi::platform::windows::http {
namespace {

using hmi::http::Error;
using hmi::http::Result;
using hmi::http::State;

std::wstring widen(const char* text, std::size_t length) {
  if (length == 0U) {
    return {};
  }
  const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text,
                                       static_cast<int>(length), nullptr, 0);
  if (size <= 0) {
    return {};
  }
  std::wstring output(static_cast<std::size_t>(size), L'\0');
  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, static_cast<int>(length),
                      output.data(), size);
  return output;
}

Error error_for(DWORD code) noexcept {
  switch (code) {
    case ERROR_WINHTTP_TIMEOUT:
      return Error::timeout;
    case ERROR_WINHTTP_OPERATION_CANCELLED:
      return Error::cancelled;
    case ERROR_WINHTTP_SECURE_FAILURE:
    case ERROR_WINHTTP_SECURE_CERT_DATE_INVALID:
    case ERROR_WINHTTP_SECURE_CERT_CN_INVALID:
    case ERROR_WINHTTP_SECURE_INVALID_CA:
    case ERROR_WINHTTP_SECURE_CERT_REV_FAILED:
    case ERROR_WINHTTP_SECURE_CHANNEL_ERROR:
    case ERROR_WINHTTP_SECURE_INVALID_CERT:
    case ERROR_WINHTTP_SECURE_CERT_REVOKED:
    case ERROR_WINHTTP_SECURE_CERT_WRONG_USAGE:
    case ERROR_WINHTTP_CLIENT_AUTH_CERT_NEEDED:
      return Error::tls;
    default:
      return Error::network;
  }
}

bool start_hook(void* context, const hmi::http::Request& request, std::uint8_t* response,
                std::size_t capacity) noexcept {
  return static_cast<WinHttpClient*>(context)->start(request, response, capacity);
}

Result poll_hook(void* context) noexcept {
  return static_cast<WinHttpClient*>(context)->poll();
}

void cancel_hook(void* context) noexcept { static_cast<WinHttpClient*>(context)->cancel(); }

}  // namespace

WinHttpClient::WinHttpClient() noexcept {
  work_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  session_ = WinHttpOpen(L"hmi-simulator/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                         WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (session_ != nullptr) {
    // 서버가 TLS 1.3을 쓰므로 1.2·1.3을 함께 허용한다. 지원하지 않는 OS면 기본값을 쓴다.
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    if (!WinHttpSetOption(session_, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols,
                          sizeof(protocols))) {
      protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
      WinHttpSetOption(session_, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
    }
  }
  if (work_event_ != nullptr) {
    worker_ = std::thread([this]() noexcept { run(); });
  }
}

WinHttpClient::~WinHttpClient() {
  stop_requested_ = true;
  cancel();
  if (work_event_ != nullptr) {
    SetEvent(work_event_);
  }
  if (worker_.joinable()) {
    worker_.join();
  }
  if (session_ != nullptr) {
    WinHttpCloseHandle(session_);
  }
  if (work_event_ != nullptr) {
    CloseHandle(work_event_);
  }
}

hmi::http::HttpsClientPort WinHttpClient::port() noexcept {
  return {this, &start_hook, &poll_hook, &cancel_hook};
}

bool WinHttpClient::start(const hmi::http::Request& request, std::uint8_t* response,
                          std::size_t capacity) noexcept {
  if (work_event_ == nullptr || session_ == nullptr || response == nullptr || capacity == 0U ||
      request.url[0] == '\0' || request.body_length > sizeof(request.body) ||
      request.header_count > hmi::http::kMaxHeaders) {
    return false;
  }
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (result_.state == State::running) {
      return false;
    }
    request_ = request;
    response_ = response;
    capacity_ = capacity;
    cancel_requested_ = false;
    result_ = Result{};
    result_.state = State::running;
  }
  SetEvent(work_event_);
  return true;
}

Result WinHttpClient::poll() const noexcept {
  const std::lock_guard<std::mutex> lock(mutex_);
  return result_;
}

void WinHttpClient::cancel() noexcept {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (result_.state != State::running) {
    return;
  }
  cancel_requested_ = true;
  // 진행 중 동기 호출은 request handle을 닫으면 ERROR_WINHTTP_OPERATION_CANCELLED로 끝난다.
  if (active_handle_ != nullptr) {
    WinHttpCloseHandle(active_handle_);
    active_handle_ = nullptr;
  }
}

bool WinHttpClient::attach(void* handle) noexcept {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (cancel_requested_) {
    return false;
  }
  active_handle_ = handle;
  return true;
}

void WinHttpClient::detach(void* handle) noexcept {
  const std::lock_guard<std::mutex> lock(mutex_);
  // 취소가 이미 닫았으면 다시 닫지 않는다.
  if (active_handle_ == handle) {
    WinHttpCloseHandle(handle);
    active_handle_ = nullptr;
  }
}

void WinHttpClient::run() noexcept {
  while (true) {
    WaitForSingleObject(work_event_, INFINITE);
    if (stop_requested_) {
      return;
    }
    {
      const std::lock_guard<std::mutex> lock(mutex_);
      if (result_.state != State::running) {
        continue;
      }
    }
    Result result = perform();
    const std::lock_guard<std::mutex> lock(mutex_);
    if (cancel_requested_) {
      result = Result{};
      result.state = State::failed;
      result.error = Error::cancelled;
    }
    result_ = result;
  }
}

Result WinHttpClient::perform() noexcept {
  Result result;
  result.state = State::failed;
  const hmi::http::Request& request = request_;
  const std::wstring url = widen(request.url, std::strlen(request.url));
  URL_COMPONENTS parts{};
  parts.dwStructSize = sizeof(parts);
  parts.dwHostNameLength = static_cast<DWORD>(-1);
  parts.dwUrlPathLength = static_cast<DWORD>(-1);
  parts.dwExtraInfoLength = static_cast<DWORD>(-1);
  if (url.empty() || !WinHttpCrackUrl(url.c_str(), 0, 0, &parts) || parts.dwHostNameLength == 0U ||
      (parts.nScheme != INTERNET_SCHEME_HTTPS && parts.nScheme != INTERNET_SCHEME_HTTP)) {
    result.error = Error::invalid_request;
    return result;
  }
  const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
  std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
  if (parts.dwExtraInfoLength != 0U) {
    path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
  }
  if (path.empty()) {
    path = L"/";
  }
  const bool secure = parts.nScheme == INTERNET_SCHEME_HTTPS;

  HINTERNET connect = WinHttpConnect(session_, host.c_str(), parts.nPort, 0);
  if (connect == nullptr) {
    result.error = error_for(GetLastError());
    return result;
  }
  const wchar_t* method = request.method == hmi::http::Method::post ? L"POST" : L"GET";
  HINTERNET handle = WinHttpOpenRequest(connect, method, path.c_str(), nullptr,
                                        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                        secure ? WINHTTP_FLAG_SECURE : 0);
  if (handle == nullptr) {
    result.error = error_for(GetLastError());
    WinHttpCloseHandle(connect);
    return result;
  }
  if (!attach(handle)) {
    WinHttpCloseHandle(handle);
    WinHttpCloseHandle(connect);
    result.error = Error::cancelled;
    return result;
  }
  const auto finish = [&](Error error) noexcept {
    result.error = error;
    detach(handle);
    WinHttpCloseHandle(connect);
    return result;
  };

  const int timeout = static_cast<int>(request.timeout_ms == 0U ? 20000U : request.timeout_ms);
  WinHttpSetTimeouts(handle, timeout, timeout, timeout, timeout);
  std::wstring headers;
  for (std::size_t index = 0U; index < request.header_count; ++index) {
    const hmi::http::Header& header = request.headers[index];
    headers += widen(header.name, std::strlen(header.name));
    headers += L": ";
    headers += widen(header.value, std::strlen(header.value));
    headers += L"\r\n";
  }
  if (!headers.empty() &&
      !WinHttpAddRequestHeaders(handle, headers.c_str(), static_cast<DWORD>(-1),
                                WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE)) {
    return finish(Error::invalid_request);
  }
  const DWORD body_length = request.body_length;
  void* body = body_length == 0U ? WINHTTP_NO_REQUEST_DATA
                                 : const_cast<char*>(request.body);
  if (!WinHttpSendRequest(handle, WINHTTP_NO_ADDITIONAL_HEADERS, 0, body, body_length,
                          body_length, 0) ||
      !WinHttpReceiveResponse(handle, nullptr)) {
    return finish(error_for(GetLastError()));
  }
  DWORD status = 0U;
  DWORD status_size = sizeof(status);
  if (!WinHttpQueryHeaders(handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                           WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size,
                           WINHTTP_NO_HEADER_INDEX)) {
    return finish(error_for(GetLastError()));
  }
  // 소켓 시간 제한과 별도로 본문 전체에 걸리는 시간도 제한한다.
  const ULONGLONG deadline = GetTickCount64() + static_cast<ULONGLONG>(timeout);
  std::size_t used = 0U;
  while (true) {
    DWORD available = 0U;
    if (!WinHttpQueryDataAvailable(handle, &available)) {
      return finish(error_for(GetLastError()));
    }
    if (available == 0U) {
      break;
    }
    if (used + available > capacity_) {
      result.body_bytes = used;
      return finish(Error::too_large);
    }
    DWORD read = 0U;
    if (!WinHttpReadData(handle, response_ + used, available, &read)) {
      return finish(error_for(GetLastError()));
    }
    if (read == 0U) {
      break;
    }
    used += read;
    if (GetTickCount64() > deadline) {
      return finish(Error::timeout);
    }
  }
  result.state = State::completed;
  result.status_code = static_cast<std::uint16_t>(status);
  result.body_bytes = used;
  return finish(Error::none);
}

}  // namespace hmi::platform::windows::http
