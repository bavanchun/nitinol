#include "calendar/google_oauth.h"

#include "core/deferred_call.h"

#include <utility>

namespace calendar {

  GoogleOAuthBroker::GoogleOAuthBroker(HttpClient&) {}

  void GoogleOAuthBroker::start(std::function<void(bool, StartResult)> cb) {
    DeferredCall::callLater([cb = std::move(cb)] { cb(false, {}); });
  }

  void GoogleOAuthBroker::poll(const std::string&, std::function<void(PollStatus, OAuthTokens)> cb) {
    DeferredCall::callLater([cb = std::move(cb)] { cb(PollStatus::Error, {}); });
  }

  void GoogleOAuthBroker::refresh(const std::string&, std::function<void(bool, bool, OAuthTokens)> cb) {
    DeferredCall::callLater([cb = std::move(cb)] { cb(false, false, {}); });
  }

} // namespace calendar
