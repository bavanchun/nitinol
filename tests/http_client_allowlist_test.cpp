#include "core/deferred_call.h"
#include "net/http_client.h"
#include "tests/test_check.h"

#include <cerrno>
#include <cstdint>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

int main() {
  const int listener = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  TEST_CHECK(listener >= 0);
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  TEST_CHECK(::bind(listener, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0);
  TEST_CHECK(::listen(listener, 1) == 0);
  socklen_t len = sizeof(address);
  TEST_CHECK(::getsockname(listener, reinterpret_cast<sockaddr*>(&address), &len) == 0);
  const std::string authority = "127.0.0.1:" + std::to_string(ntohs(address.sin_port));
  const auto url = "https://" + authority + "/";

  HttpClient client;
  int rejected = 0;
  auto checkFailure = [&](bool success) {
    TEST_CHECK(!success);
    ++rejected;
  };
  client.download(url, "blocked.part-test", checkFailure);
  client.post(url, {}, "text/plain", checkFailure);
  client.request({.url = url}, [&](HttpResponse response) { checkFailure(response.transportOk); });
  TEST_CHECK(client.startStream({.url = url}, {}, [&](HttpStreamResult response) {
    checkFailure(response.transportOk);
  }) == 0);

  client.setAllowedHttpsHosts({"localhost"});
  client.request({.url = url}, [&](HttpResponse response) { checkFailure(response.transportOk); });
  client.setAllowedHttpsHosts({"127.0.0.1"});
  client.request({.url = "http://" + authority}, [&](HttpResponse response) { checkFailure(response.transportOk); });

  TEST_CHECK(rejected == 0);
  TEST_CHECK(client.timeoutMs() == -1);
  for (auto& callback : DeferredCall::takePending()) {
    callback();
  }
  TEST_CHECK(rejected == 6);
  TEST_CHECK(::accept(listener, nullptr, nullptr) < 0 && errno == EAGAIN);
  ::close(listener);
}
