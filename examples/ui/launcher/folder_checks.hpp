#pragma once
// What is in the folders the player chose, found out away from the UI thread. A share that is gone or a disk that has to
// wake up holds a file call for seconds, sometimes for half a minute; the window must not wait with it. The UI thread asks
// Checks for the last answer (or "checking"), the looking happens in Lanes: one thread for each drive or server, so a dead
// one holds up neither the other folders nor more than one thread. A folder that does not answer in time is said to be
// unreachable; an answer that comes later still counts, one for an older choice never does. tests/folder_checks_test.cpp.
#include <Windows.h>

#include <algorithm>
#include <chrono>
#include <cwctype>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace sixm::launcher::folders {

enum class Reach { there, missing, unreachable };

// What a failed look at a folder means. `root`: GetDriveTypeW of its drive (a mapped drive that is not connected says
// "path not found", like a folder that was deleted).
inline Reach reach_of(DWORD error, UINT root) {
    switch (error) {
    case ERROR_BAD_NETPATH: case ERROR_BAD_NET_NAME: case ERROR_NETNAME_DELETED: case ERROR_NETWORK_BUSY: case ERROR_UNEXP_NET_ERR:
    case ERROR_REM_NOT_LIST: case ERROR_DEV_NOT_EXIST: case ERROR_NOT_READY: case ERROR_SEM_TIMEOUT: case ERROR_NO_NET_OR_BAD_PATH:
    case ERROR_NETWORK_UNREACHABLE: case ERROR_HOST_UNREACHABLE: case ERROR_CONNECTION_UNAVAIL: case ERROR_NOT_CONNECTED: case ERROR_NO_NETWORK:
    case ERROR_CONNECTION_REFUSED: case ERROR_CONNECTION_ABORTED: case ERROR_BAD_DEV_TYPE: case ERROR_LOGON_FAILURE:
        return Reach::unreachable;
    default:
        return root == DRIVE_NO_ROOT_DIR ? Reach::unreachable : Reach::missing;
    }
}
// Not on the UI thread.
inline Reach reach(const std::filesystem::path& dir) {
    const DWORD a = GetFileAttributesW(dir.c_str());
    if (a != INVALID_FILE_ATTRIBUTES) return a & FILE_ATTRIBUTE_DIRECTORY ? Reach::there : Reach::missing;
    const DWORD error = GetLastError();
    if (dir.native().size() < 2 || dir.native()[1] != L':') return reach_of(error, DRIVE_UNKNOWN);
    const auto root = dir.root_name().wstring() + L"\\";
    if (GetFileAttributesW(root.c_str()) == INVALID_FILE_ATTRIBUTES) return Reach::unreachable; // the whole drive is gone
    return reach_of(error, GetDriveTypeW(root.c_str()));
}

// The last answer for each folder field ("install-1 host"). UI thread only; it never touches a folder itself.
template <class Facts>
class Checks {
public:
    using Clock = std::chrono::steady_clock;
    // `start` begins one look at the folder; its answer comes back through finish() with the ticket.
    using Start = std::function<void(std::uint64_t ticket)>;
    enum class State { checking, answered, silent };
    struct View {
        State state;
        const Facts* facts; // the last answer for this choice; null while there is none
    };

    // `key` names the choice (what kind of folder, and the folder). A new one starts a look; the same one never does.
    View get(const std::string& slot, const std::wstring& key, Clock::time_point now, const Start& start) {
        auto& s = slots_[slot];
        if (s.key != key || s.ticket == 0) {
            s = Slot{};
            s.key = key;
            begin(s, now, start);
        }
        return view(s);
    }
    // Look again (the player opened the page, pressed Validate or Join). What was known stays until the answer.
    void again(const std::string& slot, Clock::time_point now, const Start& start) {
        const auto it = slots_.find(slot);
        if (it != slots_.end() && !it->second.running) begin(it->second, now, start);
    }
    // True when the answer changes what is shown. False for an older choice.
    bool finish(const std::string& slot, std::uint64_t ticket, Facts facts) {
        const auto it = slots_.find(slot);
        if (it == slots_.end() || !it->second.running || it->second.ticket != ticket) return false;
        Slot& s = it->second;
        s.running = false;
        const bool changed = s.silent || !s.facts || !(*s.facts == facts);
        s.silent = false;
        s.facts = std::move(facts);
        return changed;
    }
    // Folders that have been silent for `limit`. True when one is new.
    bool overdue(Clock::time_point now, Clock::duration limit) {
        bool changed = false;
        for (auto& [name, s] : slots_)
            if (s.running && !s.silent && now - s.since >= limit) s.silent = changed = true;
        return changed;
    }
    // Something to wait for: a look is running and its folder is not known to be silent.
    bool pending(const std::string& slot) const {
        const auto it = slots_.find(slot);
        return it != slots_.end() && it->second.running && !it->second.silent;
    }
    // Not even a first answer yet, and still worth waiting for.
    bool unknown(const std::string& slot) const {
        const auto it = slots_.find(slot);
        return it != slots_.end() && it->second.running && !it->second.silent && !it->second.facts;
    }
    // The answer for this choice if there is one; starts nothing.
    const Facts* known(const std::string& slot, const std::wstring& key) const {
        const auto it = slots_.find(slot);
        return it != slots_.end() && it->second.key == key && !it->second.silent && it->second.facts ? &*it->second.facts : nullptr;
    }
    void forget(const std::string& slot) { slots_.erase(slot); }

private:
    struct Slot {
        std::wstring key;
        std::uint64_t ticket = 0;
        Clock::time_point since{};
        bool running = false, silent = false;
        std::optional<Facts> facts;
    };
    void begin(Slot& s, Clock::time_point now, const Start& start) {
        s.ticket = ++last_;
        s.running = true;
        s.since = now;
        start(s.ticket);
    }
    static View view(const Slot& s) {
        return {s.silent ? State::silent : s.facts ? State::answered : State::checking, s.facts ? &*s.facts : nullptr};
    }
    std::map<std::string, Slot> slots_;
    std::uint64_t last_ = 0;
};

// Work for each drive ("c:") or server ("\\nas"), in order, by one thread each. Any thread.
template <class Job>
class Lanes {
public:
    static std::wstring lane(const std::filesystem::path& dir) {
        std::wstring name = dir.root_name().wstring();
        for (auto& c : name) c = c == L'/' ? L'\\' : static_cast<wchar_t>(std::towlower(c));
        return name;
    }
    // True: the caller starts a thread for this lane, which calls next() until it is empty. A job that waits for the
    // same slot is replaced: only the newest is wanted.
    bool push(const std::wstring& lane, Job job) {
        const std::lock_guard lock(m_);
        auto& queue = lanes_[lane];
        std::erase_if(queue.waiting, [&](const Job& j) { return j.slot == job.slot; });
        queue.waiting.push_back(std::move(job));
        return !std::exchange(queue.busy, true);
    }
    std::optional<Job> next(const std::wstring& lane) {
        const std::lock_guard lock(m_);
        const auto it = lanes_.find(lane);
        if (it == lanes_.end()) return std::nullopt;
        if (it->second.waiting.empty()) {
            lanes_.erase(it);
            return std::nullopt;
        }
        Job job = std::move(it->second.waiting.front());
        it->second.waiting.pop_front();
        return job;
    }

private:
    struct Queue {
        std::deque<Job> waiting;
        bool busy = false;
    };
    std::mutex m_;
    std::map<std::wstring, Queue> lanes_;
};

// Things to do once an answer is there, or at the latest at `until`. UI thread only.
class Waits {
public:
    using Clock = std::chrono::steady_clock;
    // Runs `go` now when `ready` already says so. False: it waits.
    bool add(std::function<bool()> ready, Clock::time_point until, std::function<void()> go) {
        if (ready()) {
            go();
            return true;
        }
        waits_.push_back({std::move(ready), until, std::move(go)});
        return false;
    }
    // Each `go` runs once, in the order it was added; it may add more.
    void run(Clock::time_point now) {
        std::vector<Wait> due, rest;
        for (auto& w : waits_) (now >= w.until || w.ready() ? due : rest).push_back(std::move(w));
        waits_ = std::move(rest);
        for (auto& w : due) w.go();
    }
    std::size_t size() const { return waits_.size(); }

private:
    struct Wait {
        std::function<bool()> ready;
        Clock::time_point until;
        std::function<void()> go;
    };
    std::vector<Wait> waits_;
};

} // namespace sixm::launcher::folders
