// Thread-safe queue of tasks executed on the host's UI thread.
#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <exception>
#include <functional>
#include <map>
#include <mutex>
#include <new>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>

namespace msix::ui::detail {

class TaskQueue {
public:
    using Clock = std::chrono::steady_clock;
    /// Where failed tasks are logged (see set_failure_log). Called on the thread running run_pending; never throws out.
    using FailureLog = std::function<void(const std::string& message)>;
    /// The same exception type is logged at most once in this period; repeats are counted into the next line.
    static constexpr std::chrono::seconds failure_log_period{30};

    /// `wake` is called (from the posting thread, without the lock held) after each
    /// post so the UI thread knows to run_pending(); the Host posts a window message.
    explicit TaskQueue(std::function<void()> wake = {}) : wake_(std::move(wake)) {}

    /// Logs tasks that threw: one line per exception type (std::bad_alloc, the std::exception's dynamic type, or
    /// "unknown exception") at most every failure_log_period, naming how many more of that type there were since.
    /// Call before the queue runs (the Host does in start()). `now` is for tests.
    void set_failure_log(FailureLog log, std::function<Clock::time_point()> now = {}) {
        failure_log_ = std::move(log);
        now_ = std::move(now);
    }

    /// Thread-safe. Returns false (and drops the task) after close().
    bool post(std::function<void()> task) {
        std::function<void()> wake;
        {
            std::lock_guard lock(m_);
            if (closed_) return false;
            tasks_.push_back(std::move(task));
            wake = wake_;
        }
        if (wake) wake();
        return true;
    }

    /// Runs the tasks queued so far (tasks they post run on the next call). A task that throws is counted in
    /// failed(), logged (set_failure_log) and the next one runs: nothing escapes into the window procedure that called
    /// this, where an exception ends the whole process (std::bad_alloc when Windows is short of memory, for example).
    /// One thread at a time (the Host's UI thread).
    std::size_t run_pending() {
        std::vector<std::function<void()>> batch;
        {
            std::lock_guard lock(m_);
            batch.swap(tasks_);
        }
        // Stop as soon as a task closed the queue, e.g. by destroying its owner (audit R-M6).
        std::size_t ran = 0;
        for (auto& t : batch) {
            if (closed()) break;
            try {
                t();
            } catch (...) {
                failed_.fetch_add(1, std::memory_order_relaxed);
                log_failure(std::current_exception());
            }
            ++ran;
        }
        return ran;
    }

    /// Tasks that threw (run_pending went on with the next one).
    std::size_t failed() const { return failed_.load(std::memory_order_relaxed); }

    /// Stops accepting tasks and drops queued ones.
    void close() {
        std::vector<std::function<void()>> dropped;
        {
            std::lock_guard lock(m_);
            closed_ = true;
            wake_ = nullptr;
            dropped.swap(tasks_);
        }
    }

    bool closed() const {
        std::lock_guard lock(m_);
        return closed_;
    }

private:
    // Reporting needs memory too: whatever cannot be reported (or a log that throws) is dropped, never rethrown.
    void log_failure(const std::exception_ptr& error) noexcept {
        try {
            if (!failure_log_) return;
            std::string type, what;
            try {
                std::rethrow_exception(error);
            } catch (const std::bad_alloc&) {
                type = "std::bad_alloc";
                what = "out of memory";
            } catch (const std::exception& e) {
                type = typeid(e).name();
                what = e.what();
            } catch (...) {
                type = "unknown exception";
            }
            const auto now = now_ ? now_() : Clock::now();
            auto it = failure_notes_.find(type);
            if (it != failure_notes_.end() && now - it->second.last < failure_log_period) {
                ++it->second.repeats;
                return;
            }
            if (it == failure_notes_.end()) {
                if (failure_notes_.size() >= 64) failure_notes_.clear(); // bounded: a flood of new types starts over
                it = failure_notes_.emplace(type, FailureNote{}).first;
            }
            std::string message = "msix_ui: a task posted to the UI thread threw " + type;
            if (!what.empty()) message += " (" + what.substr(0, 200) + ")";
            message += "; the queue went on with the next task";
            if (it->second.repeats) message += " (" + std::to_string(it->second.repeats) + " more of this type since the last report)";
            it->second.last = now;
            it->second.repeats = 0;
            failure_log_(message);
        } catch (...) {
        }
    }

    struct FailureNote {
        Clock::time_point last{};
        std::size_t repeats = 0;
    };

    mutable std::mutex m_;
    std::vector<std::function<void()>> tasks_;
    std::function<void()> wake_;
    bool closed_ = false;
    std::atomic<std::size_t> failed_{0};
    FailureLog failure_log_;                         // set before the queue runs; read by run_pending only
    std::function<Clock::time_point()> now_;
    std::map<std::string, FailureNote> failure_notes_; // run_pending's thread only
};

} // namespace msix::ui::detail
