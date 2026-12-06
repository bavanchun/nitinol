#include "core/deferred_call.h"
#include "net/http_client.h"
#include "tests/test_check.h"

#include <cerrno>
#include <cstdint>
#include <netinet/in.h>
#include <string>
#include <string_view>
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

  // allowsUrl() decides without touching the network.
  HttpClient policy;
  TEST_CHECK(!policy.allowsUrl("https://example.com/")); // empty list
  policy.setAllowedHttpsHosts({"example.com"});
  TEST_CHECK(policy.allowsUrl("https://example.com/"));
  TEST_CHECK(policy.allowsUrl("https://example.com:8443/path?q=1"));
  TEST_CHECK(policy.allowsUrl("https://EXAMPLE.Com/"));
  TEST_CHECK(policy.allowsUrl("https://example.com./"));
  TEST_CHECK(!policy.allowsUrl("http://example.com/"));
  TEST_CHECK(!policy.allowsUrl("https://other.example.org/"));
  TEST_CHECK(!policy.allowsUrl("https://sub.example.com/"));
  TEST_CHECK(!policy.allowsUrl("https://user@example.com/"));
  TEST_CHECK(!policy.allowsUrl("https://user:pw@example.com/"));
  TEST_CHECK(!policy.allowsUrl("https://example.com@evil.example.org/"));
  TEST_CHECK(!policy.allowsUrl("https://evil.example.org/https://example.com/"));
  TEST_CHECK(!policy.allowsUrl(""));
  TEST_CHECK(!policy.allowsUrl(std::string_view("https://example.com/\0x", 22)));

  policy.setAllowedHttpsHosts({"Example.COM."});
  TEST_CHECK(policy.allowsUrl("https://example.com/"));

  policy.setAllowedHttpsHosts({"[fe80::1]"});
  TEST_CHECK(policy.allowsUrl("https://[fe80::1]/"));
  TEST_CHECK(!policy.allowsUrl("https://[fe80::1%25eth0]/")); // zone id changes the destination

  // Malformed entries are skipped, never widened into a match.
  policy.setAllowedHttpsHosts({"https://example.com", "example.com/path", "example.com:443", "exa mple.com", "", "."});
  TEST_CHECK(!policy.allowsUrl("https://example.com/"));
  policy.setAllowedHttpsHosts({"https://bad.example", "example.com"});
  TEST_CHECK(policy.allowsUrl("https://example.com/"));

  policy.setOfflineMode(true);
  TEST_CHECK(!policy.allowsUrl("https://example.com/"));
}
