#pragma once

#include <chrono>
#include <string_view>

namespace sixm::launcher::admission {
inline bool join_busy(bool hasController, std::string_view state) {
    return hasController || state == "launching" || state == "disconnecting";
}

// A failed background /me request is not a sign-out. Only retain an identity
// already verified for the current session. Joining still requires a new ticket.
inline bool preserve_profile(int status, std::string_view state, bool verified, bool sameSession) {
    return state == "signed_in" && verified && sameSession &&
           (status == 0 || status == 408 || status == 429 || (status >= 500 && status < 600));
}

// One more request is allowed only for a broken connection or a gateway
// failure. Leave room in the controller's 45-second wait for the reply.
inline bool retry_ticket(int status, bool retried, std::chrono::steady_clock::duration elapsed) {
    return !retried && elapsed < std::chrono::seconds(15) &&
           (status == 0 || status == 502 || status == 503 || status == 504);
}
} // namespace sixm::launcher::admission
