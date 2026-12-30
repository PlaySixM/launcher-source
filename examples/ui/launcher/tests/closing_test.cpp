// Closing SixM does not wait for a request that hangs (closing.hpp).
#include "../closing.hpp"

#include <cstdio>
#include <stdexcept>
#include <string>

namespace cl = sixm::launcher::closing;
using namespace std::chrono_literals;
static int failed = 0;
static void check(bool ok, const char* what) {
    std::printf("  [%s] %s\n", ok ? " ok " : "FAIL", what);
    if (!ok) ++failed;
}

int main() {
    const auto hang = [stop = std::make_shared<std::atomic<bool>>(false)] {
        for (int i = 0; i < 1000 && !*stop; ++i) std::this_thread::sleep_for(10ms); // a server that never answers
        return 1;
    };
    check(cl::wait([] { return std::string("answer"); }) == "answer", "open: the answer");
    check(cl::wait([] { std::this_thread::sleep_for(120ms); return 7; }, 0ms) == 7, "open: a slow answer is waited for");
    bool thrown = false;
    try { cl::wait([]() -> int { throw std::runtime_error("x"); }); } catch (const std::runtime_error&) { thrown = true; }
    check(thrown, "an exception reaches the worker, not the process");

    // The launcher's own way: a worker in the middle of a request, and closing joins it.
    for (const auto grace : {0ms, 800ms}) {
        cl::open();
        bool answered = true;
        std::thread worker([&] { answered = cl::wait(hang, grace).has_value(); });
        std::this_thread::sleep_for(100ms);
        const auto t0 = cl::Clock::now();
        cl::begin();
        worker.join();
        check(!answered && cl::Clock::now() - t0 < 1000ms, grace == 0ms ? "closing leaves a check at once" : "closing leaves a request within a second");
    }
    // Several requests in one job, or a job that starts late, share that second.
    {
        const auto t0 = cl::Clock::now();
        for (int i = 0; i < 5; ++i) cl::wait(hang);
        check(cl::Clock::now() - t0 < 200ms, "a request started after that is not sent");
    }
    // A sign-out that is nearly done still gets through.
    {
        cl::open();
        std::optional<int> done;
        std::thread worker([&] { done = cl::wait([] { std::this_thread::sleep_for(300ms); return 5; }); });
        std::this_thread::sleep_for(50ms);
        cl::begin();
        worker.join();
        check(done == 5, "a request that is nearly done finishes");
    }
    cl::open();
    check(!cl::begun() && cl::wait([] { return 3; }) == 3, "the window opened again: requests work");
    std::printf(failed ? "%d failed\n" : "closing passed\n", failed);
    return failed ? 1 : 0;
}
