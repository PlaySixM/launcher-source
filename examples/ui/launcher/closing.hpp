#pragma once
// Closing SixM never waits for the network. The launcher's workers are joined when it closes, and a name lookup, a
// connection or a request to a server that does not answer cannot be stopped from outside. Such a step therefore runs on
// its own thread with its own copies; the worker waits for it here, and no longer than `grace` once SixM closes.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <memory>
#include <mutex>
#include <optional>
#include <system_error>
#include <thread>
#include <type_traits>
#include <utility>

namespace sixm::launcher::closing {

using Clock = std::chrono::steady_clock;
inline std::atomic<Clock::rep> since{0}; // when closing began; 0: SixM is open

inline void begin() { since = Clock::now().time_since_epoch().count(); }
inline void open() { since = 0; } // the window is opened again in this process
inline bool begun() { return since != 0; }
inline bool over(std::chrono::milliseconds grace) {
    const auto at = since.load();
    return at != 0 && Clock::now() - Clock::time_point(Clock::duration(at)) >= grace;
}

// What `f` returns; nothing when SixM closed first. `f` may outlive the caller: it must own everything it uses. `grace`
// lets a request that is nearly done finish (a sign-out), below the second a player may wait.
template <class F>
auto wait(F f, std::chrono::milliseconds grace = std::chrono::milliseconds(800)) -> std::optional<std::invoke_result_t<F&>> {
    using R = std::invoke_result_t<F&>;
    struct Shared {
        std::mutex m;
        std::condition_variable cv;
        std::optional<R> result;
        std::exception_ptr error;
        bool done = false;
    };
    if (over(grace)) return std::nullopt;
    auto shared = std::make_shared<Shared>();
    auto job = std::make_shared<F>(std::move(f));
    const auto run = [shared, job] {
        std::optional<R> result;
        std::exception_ptr error;
        try {
            result.emplace((*job)());
        } catch (...) {
            error = std::current_exception();
        }
        std::lock_guard lock(shared->m);
        shared->result = std::move(result);
        shared->error = error;
        shared->done = true;
        shared->cv.notify_all();
    };
    try {
        std::thread(run).detach();
    } catch (const std::system_error&) {
        run(); // no thread left: as before, on the worker itself
    }
    std::unique_lock lock(shared->m);
    while (!shared->cv.wait_for(lock, std::chrono::milliseconds(50), [&] { return shared->done; }))
        if (over(grace)) return std::nullopt;
    if (shared->error) std::rethrow_exception(shared->error);
    return std::move(shared->result);
}

}  // namespace sixm::launcher::closing
