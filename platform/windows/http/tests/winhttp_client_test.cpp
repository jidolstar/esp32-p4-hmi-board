// 인터넷 대신 127.0.0.1 loopback의 가짜 HTTP 서버로 WinHTTP adapter를 검사한다.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

#include "http/winhttp_client.hpp"

namespace {

namespace http = hmi::http;
using hmi::platform::windows::http::WinHttpClient;

/** 연결 하나마다 handler를 부르는 loopback 서버다. handler는 받은 요청 원문을 받는다. */
class LoopbackServer {
 public:
  using Handler = std::function<void(SOCKET client, const std::string& request)>;

  explicit LoopbackServer(Handler handler) : handler_(std::move(handler)) {
    listener_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    assert(listener_ != INVALID_SOCKET);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    assert(bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0);
    int length = sizeof(address);
    assert(getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &length) == 0);
    port_ = ntohs(address.sin_port);
    assert(listen(listener_, 4) == 0);
    thread_ = std::thread([this]() { run(); });
  }

  ~LoopbackServer() {
    stop_ = true;
    closesocket(listener_);
    thread_.join();
  }

  [[nodiscard]] unsigned short port() const { return port_; }
  [[nodiscard]] std::string last_request() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return last_request_;
  }

 private:
  void run() {
    while (!stop_) {
      SOCKET client = accept(listener_, nullptr, nullptr);
      if (client == INVALID_SOCKET) {
        return;
      }
      std::string request;
      char buffer[1024];
      std::size_t body_needed = std::string::npos;
      while (true) {
        const int received = recv(client, buffer, sizeof(buffer), 0);
        if (received <= 0) {
          break;
        }
        request.append(buffer, static_cast<std::size_t>(received));
        const std::size_t end = request.find("\r\n\r\n");
        if (end == std::string::npos) {
          continue;
        }
        if (body_needed == std::string::npos) {
          body_needed = 0U;
          const std::size_t length = request.find("Content-Length: ");
          if (length != std::string::npos && length < end) {
            body_needed = static_cast<std::size_t>(std::strtoul(request.c_str() + length + 16, nullptr, 10));
          }
        }
        if (request.size() >= end + 4U + body_needed) {
          break;
        }
      }
      {
        const std::lock_guard<std::mutex> lock(mutex_);
        last_request_ = request;
      }
      handler_(client, request);
      closesocket(client);
    }
  }

  Handler handler_;
  SOCKET listener_ = INVALID_SOCKET;
  unsigned short port_ = 0;
  std::thread thread_;
  std::atomic<bool> stop_{false};
  mutable std::mutex mutex_;
  std::string last_request_;
};

void send_text(SOCKET client, const std::string& text) {
  send(client, text.data(), static_cast<int>(text.size()), 0);
}

http::Request make_request(unsigned short port, const char* path) {
  http::Request request{};
  std::snprintf(request.url, sizeof(request.url), "http://127.0.0.1:%u%s",
                static_cast<unsigned>(port), path);
  std::snprintf(request.headers[0].name, sizeof(request.headers[0].name), "X-API-Key");
  std::snprintf(request.headers[0].value, sizeof(request.headers[0].value), "secret-key");
  std::snprintf(request.headers[1].name, sizeof(request.headers[1].name), "Accept");
  std::snprintf(request.headers[1].value, sizeof(request.headers[1].value), "application/json");
  request.header_count = 2U;
  request.timeout_ms = 3000U;
  return request;
}

http::Result wait(WinHttpClient& client, DWORD limit_ms = 8000U) {
  const ULONGLONG deadline = GetTickCount64() + limit_ms;
  while (GetTickCount64() < deadline) {
    const http::Result result = client.poll();
    if (result.state != http::State::running) {
      return result;
    }
    Sleep(10);
  }
  assert(false && "요청이 시간 안에 끝나지 않았다");
  return {};
}

void test_get_chunked() {
  LoopbackServer server([](SOCKET client, const std::string&) {
    send_text(client,
              "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nTransfer-Encoding: chunked\r\n"
              "Connection: close\r\n\r\n5\r\nhello\r\n6\r\n world\r\n0\r\n\r\n");
  });
  WinHttpClient client;
  const http::HttpsClientPort port = client.port();
  assert(port.valid());
  std::uint8_t buffer[64]{};
  const http::Request request = make_request(server.port(), "/v1/sites?x=1");
  assert(port.start(port.context, request, buffer, sizeof(buffer)));
  // 진행 중에는 새 요청을 받지 않는다.
  assert(!port.start(port.context, request, buffer, sizeof(buffer)));
  const http::Result result = wait(client);
  assert(result.state == http::State::completed && result.error == http::Error::none);
  assert(result.status_code == 200U && result.body_bytes == 11U);
  assert(std::memcmp(buffer, "hello world", 11U) == 0);
  const std::string sent = server.last_request();
  assert(sent.rfind("GET /v1/sites?x=1 HTTP/1.1\r\n", 0) == 0);
  assert(sent.find("X-API-Key: secret-key\r\n") != std::string::npos);
  assert(sent.find("Accept: application/json\r\n") != std::string::npos);
}

void test_post_and_status() {
  LoopbackServer server([](SOCKET client, const std::string&) {
    send_text(client,
              "HTTP/1.1 422 Unprocessable Entity\r\nContent-Type: application/json\r\n"
              "Content-Length: 34\r\nConnection: close\r\n\r\n{\"success\":false,\"code\":\"INVALID\"}");
  });
  WinHttpClient client;
  std::uint8_t buffer[128]{};
  http::Request request = make_request(server.port(), "/v1/data/query");
  request.method = http::Method::post;
  const char body[] = R"({"mode":"latest","site_ids":["s"]})";
  std::memcpy(request.body, body, sizeof(body) - 1U);
  request.body_length = static_cast<std::uint16_t>(sizeof(body) - 1U);
  std::snprintf(request.headers[2].name, sizeof(request.headers[2].name), "Content-Type");
  std::snprintf(request.headers[2].value, sizeof(request.headers[2].value), "application/json");
  request.header_count = 3U;
  assert(client.start(request, buffer, sizeof(buffer)));
  const http::Result result = wait(client);
  // HTTP 오류 상태도 응답을 다 받았으면 completed다.
  assert(result.state == http::State::completed && result.status_code == 422U);
  assert(result.body_bytes == 34U && std::memcmp(buffer, "{\"success\":false", 16U) == 0);
  const std::string sent = server.last_request();
  assert(sent.rfind("POST /v1/data/query HTTP/1.1\r\n", 0) == 0);
  assert(sent.find("Content-Type: application/json\r\n") != std::string::npos);
  assert(sent.size() >= sizeof(body) - 1U &&
         sent.compare(sent.size() - (sizeof(body) - 1U), sizeof(body) - 1U, body) == 0);
  // 같은 client로 다음 요청을 할 수 있다.
  assert(client.start(request, buffer, sizeof(buffer)));
  assert(wait(client).status_code == 422U);
}

void test_too_large() {
  LoopbackServer server([](SOCKET client, const std::string&) {
    send_text(client,
              "HTTP/1.1 200 OK\r\nContent-Length: 20\r\nConnection: close\r\n\r\n"
              "01234567890123456789");
  });
  WinHttpClient client;
  std::uint8_t buffer[8]{};
  assert(client.start(make_request(server.port(), "/big"), buffer, sizeof(buffer)));
  const http::Result result = wait(client);
  assert(result.state == http::State::failed && result.error == http::Error::too_large);
}

void test_timeout_and_cancel() {
  std::atomic<bool> release{false};
  LoopbackServer server([&](SOCKET, const std::string&) {
    // 응답하지 않고 붙잡는다.
    while (!release) {
      Sleep(10);
    }
  });
  WinHttpClient client;
  std::uint8_t buffer[16]{};
  http::Request request = make_request(server.port(), "/slow");
  request.timeout_ms = 600U;
  assert(client.start(request, buffer, sizeof(buffer)));
  const http::Result timed_out = wait(client);
  assert(timed_out.state == http::State::failed && timed_out.error == http::Error::timeout);
  release = true;
  Sleep(50);
  release = false;

  request.timeout_ms = 10000U;
  assert(client.start(request, buffer, sizeof(buffer)));
  Sleep(200);
  const ULONGLONG started = GetTickCount64();
  client.cancel();
  const http::Result cancelled = wait(client, 3000U);
  assert(cancelled.state == http::State::failed && cancelled.error == http::Error::cancelled);
  // 취소는 시간 제한을 기다리지 않는다.
  assert(GetTickCount64() - started < 2000U);
  release = true;
}

void test_invalid_and_refused() {
  WinHttpClient client;
  std::uint8_t buffer[16]{};
  http::Request request{};
  assert(!client.start(request, buffer, sizeof(buffer)));
  std::snprintf(request.url, sizeof(request.url), "ftp://example.test/");
  assert(!client.start(request, nullptr, sizeof(buffer)));
  assert(!client.start(request, buffer, 0U));
  assert(client.start(request, buffer, sizeof(buffer)));
  assert(wait(client).error == http::Error::invalid_request);

  // 듣는 곳이 없는 port는 network 오류다.
  SOCKET probe = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  assert(bind(probe, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0);
  int length = sizeof(address);
  assert(getsockname(probe, reinterpret_cast<sockaddr*>(&address), &length) == 0);
  const unsigned short closed = ntohs(address.sin_port);
  closesocket(probe);
  assert(client.start(make_request(closed, "/"), buffer, sizeof(buffer)));
  const http::Result refused = wait(client);
  assert(refused.state == http::State::failed && refused.error == http::Error::network);
  // 취소할 요청이 없으면 아무 일도 없다.
  client.cancel();
  assert(client.poll().error == http::Error::network);
}

}  // namespace

int main() {
  WSADATA data{};
  assert(WSAStartup(MAKEWORD(2, 2), &data) == 0);
  test_get_chunked();
  test_post_and_status();
  test_too_large();
  test_timeout_and_cancel();
  test_invalid_and_refused();
  // 진행 중 요청이 있어도 소멸자가 취소하고 thread를 정리한다.
  {
    std::atomic<bool> release{false};
    LoopbackServer server([&](SOCKET, const std::string&) {
      while (!release) {
        Sleep(10);
      }
    });
    std::uint8_t buffer[16]{};
    {
      WinHttpClient client;
      assert(client.start(make_request(server.port(), "/hold"), buffer, sizeof(buffer)));
      Sleep(100);
    }
    release = true;
  }
  WSACleanup();
  return 0;
}
