// The player's folders are looked at away from the UI thread (folder_checks.hpp): a slow folder, a dead network drive, an
// answer that comes too late or for an older choice. No network: a "dead" folder is one whose look does not return.
#include "../folder_checks.hpp"
#include <atomic>
#include <cstdio>
#include <thread>

namespace f = sixm::launcher::folders;
namespace fs = std::filesystem;
using namespace std::chrono_literals;
using Checks = f::Checks<std::string>;
using State = Checks::State;
static int failed = 0;
static void check(bool ok, const char* what) {
    std::printf("  [%s] %s\n", ok ? " ok " : "FAIL", what);
    if (!ok) ++failed;
}

int main() {
    const auto t0 = Checks::Clock::now();
    const auto limit = 8s;
    std::vector<std::uint64_t> started;
    const Checks::Start start = [&](std::uint64_t t) { started.push_back(t); };
    {
        Checks c;
        const auto v = c.get("one host", L"larp|D:\\Larp", t0, start);
        check(v.state == State::checking && !v.facts && started.size() == 1 && c.pending("one host"), "a chosen folder: checking, one look");
        check(c.unknown("one host") && !c.known("one host", L"larp|D:\\Larp"), "nothing is known yet");
        check(c.get("one host", L"larp|D:\\Larp", t0, start).state == State::checking && started.size() == 1, "drawing the page again starts no second look");
        c.again("one host", t0, start);
        check(started.size() == 1, "nor does asking again while it runs");
        check(!c.overdue(t0 + 7s, limit), "slow is not dead");
        check(c.finish("one host", started[0], "1.3.1"), "the answer is shown");
        const auto a = c.get("one host", L"larp|D:\\Larp", t0, start);
        check(a.state == State::answered && *a.facts == "1.3.1" && !c.pending("one host"), "answered");
        check(c.known("one host", L"larp|D:\\Larp") && !c.known("one host", L"larp|D:\\Other") && !c.known("two host", L"larp|D:\\Larp") && started.size() == 1,
              "what is known, for this folder only");

        c.again("one host", t0 + 20s, start);
        const auto b = c.get("one host", L"larp|D:\\Larp", t0 + 20s, start);
        check(started.size() == 2 && b.state == State::answered && *b.facts == "1.3.1" && c.pending("one host") && !c.unknown("one host"), "looking again keeps what was known until the answer");
        check(!c.finish("one host", started[0], "old"), "a second answer to the first look is dropped");
        check(!c.finish("one host", started[1], "1.3.1"), "the same answer changes nothing");
        c.again("one host", t0 + 30s, start);
        check(c.finish("one host", started[2], "1.4"), "a new one does");
    }
    {
        started.clear();
        Checks c;
        c.get("one host", L"vodka|\\\\nas\\vodka", t0, start);
        check(c.overdue(t0 + 8s, limit), "a dead network drive: said once");
        check(!c.overdue(t0 + 9s, limit), "and not every second");
        const auto v = c.get("one host", L"vodka|\\\\nas\\vodka", t0 + 9s, start);
        check(v.state == State::silent && !v.facts && started.size() == 1 && !c.pending("one host"), "it is unreachable and nothing waits for it any more");
        c.again("one host", t0 + 10s, start);
        check(started.size() == 1, "no further look while the first still hangs");
        check(c.finish("one host", started[0], "0.8.1") && c.get("one host", L"vodka|\\\\nas\\vodka", t0 + 40s, start).state == State::answered, "a late answer for the same choice counts");
        c.again("one host", t0 + 50s, start);
        c.overdue(t0 + 60s, limit);
        check(c.get("one host", L"vodka|\\\\nas\\vodka", t0 + 60s, start).state == State::silent && !c.known("one host", L"vodka|\\\\nas\\vodka"), "a drive that dies later is not shown as if it were there");
        check(c.finish("one host", started[1], "0.8.1"), "and shown again when it answers the same as before");
    }
    {
        started.clear();
        Checks c;
        c.get("one host", L"larp|\\\\nas\\a", t0, start);
        c.get("one host", L"larp|D:\\b", t0 + 1s, start);
        check(started.size() == 2, "another folder: another look");
        check(!c.finish("one host", started[0], "a") && c.get("one host", L"larp|D:\\b", t0 + 1s, start).state == State::checking, "the answer for the older choice is dropped");
        check(c.finish("one host", started[1], "b"), "the one for the new choice is taken");
        c.get("one host", L"vodka|D:\\b", t0 + 2s, start);
        check(started.size() == 3, "the same folder for another host is looked at again");
        c.forget("one host");
        check(!c.finish("one host", started[2], "x") && !c.pending("one host"), "a removed installation gets no answer");
        c.get("two host", L"larp|D:\\b", t0, start);
        c.get("two game", L"game|E:\\g", t0, start);
        c.finish("two game", started[4], "g");
        check(c.pending("two host") && !c.pending("two game"), "each folder field has its own answer");
    }

    // One thread for each drive or server.
    struct Job { std::string slot; int n; };
    using Lanes = f::Lanes<Job>;
    check(Lanes::lane(L"D:\\Games\\Larp") == L"d:" && Lanes::lane(L"d:/x") == L"d:" && Lanes::lane(L"\\\\NAS\\share\\x") == L"\\\\nas" && Lanes::lane(L"relative").empty(), "the lane of a folder");
    {
        Lanes lanes;
        check(lanes.push(L"d:", {"a", 1}) && !lanes.push(L"d:", {"b", 2}) && !lanes.push(L"d:", {"b", 3}) && lanes.push(L"c:", {"c", 4}), "a thread for each lane, not for each folder");
        const auto one = lanes.next(L"d:"), two = lanes.next(L"d:");
        check(one && one->n == 1 && two && two->n == 3 && !lanes.next(L"d:"), "in order, the newest choice of a field only");
        check(lanes.push(L"d:", {"a", 5}), "a lane that is done starts again");
    }

    // A folder whose look hangs, on a real thread: another drive answers meanwhile, and nothing waits longer than its time.
    {
        Lanes lanes;
        std::atomic<bool> dead = true;
        std::atomic<int> looks = 0;
        const auto worker = [&](std::wstring lane, bool hangs) {
            return std::thread([&, lane, hangs] {
                while (const auto job = lanes.next(lane)) {
                    while (hangs && dead) std::this_thread::sleep_for(1ms);
                    ++looks;
                }
            });
        };
        lanes.push(L"\\\\nas", {"a", 1});
        auto hanging = worker(L"\\\\nas", true);
        lanes.push(L"d:", {"b", 1});
        auto alive = worker(L"d:", false);
        alive.join();
        check(looks == 1, "a dead drive does not hold up another one");
        f::Waits waits;
        int replies = 0;
        const auto now = f::Waits::Clock::now();
        check(!waits.add([] { return false; }, now + 250ms, [&] { ++replies; }), "a reply waits for the answer");
        waits.run(now + 100ms);
        const int before = replies;
        waits.run(now + 250ms);
        check(before == 0 && replies == 1 && waits.size() == 0, "but not longer than its time");
        waits.run(now + 1s);
        check(replies == 1, "and goes out once");
        dead = false;
        hanging.join();
    }
    {
        f::Waits waits;
        bool ready = false;
        std::string order;
        const auto now = f::Waits::Clock::now();
        waits.add([&] { return ready; }, now + 1h, [&] { order += 'a'; waits.add([] { return true; }, now, [&] { order += 'n'; }); });
        waits.add([&] { return ready; }, now + 1h, [&] { order += 'b'; });
        waits.run(now);
        ready = true;
        waits.run(now);
        check(order == "anb" && waits.size() == 0, "in order, and one may add another");
        check(waits.add([] { return true; }, now + 1h, [&] { order += 'c'; }) && order == "anbc", "ready already: at once");
    }

    // A folder that is not there, or a drive that is not.
    check(f::reach(fs::temp_directory_path()) == f::Reach::there, "a folder");
    check(f::reach(fs::temp_directory_path() / L"sixm-no-such-folder") == f::Reach::missing, "a folder that was deleted");
    wchar_t self[MAX_PATH]{};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    check(f::reach(self) == f::Reach::missing, "a file is no folder");
    const DWORD drives = GetLogicalDrives();
    for (wchar_t letter = L'Z'; letter > L'C'; --letter)
        if (!(drives & (1u << (letter - L'A')))) {
            check(f::reach(std::wstring(1, letter) + L":\\Games\\VODKA") == f::Reach::unreachable, "a drive that is not connected");
            break;
        }
    check(f::reach_of(ERROR_BAD_NETPATH, DRIVE_UNKNOWN) == f::Reach::unreachable && f::reach_of(ERROR_NOT_READY, DRIVE_REMOVABLE) == f::Reach::unreachable &&
              f::reach_of(ERROR_PATH_NOT_FOUND, DRIVE_NO_ROOT_DIR) == f::Reach::unreachable, "network and drive errors");
    check(f::reach_of(ERROR_PATH_NOT_FOUND, DRIVE_FIXED) == f::Reach::missing && f::reach_of(ERROR_FILE_NOT_FOUND, DRIVE_REMOTE) == f::Reach::missing, "a missing folder on a drive that answers");
    std::printf("%s\n", failed ? "folder checks: FAILED" : "folder checks: ok");
    return failed;
}
