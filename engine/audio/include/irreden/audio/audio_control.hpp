#ifndef AUDIO_CONTROL_H
#define AUDIO_CONTROL_H

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

namespace IRAudio::detail {

// One caller, one backend thread. Tasks can outlive every manager: capture only
// owned state, and leave logging and adoption of completed results to the caller.
class AudioControl {
  public:
    using Clock = std::chrono::steady_clock;
    using Task = std::function<void(const std::atomic<bool> &)>;
    enum class Completion { DONE, TIMED_OUT, QUARANTINED };

    AudioControl()
        : m_thread([state = m_state] { state->loop(); }) {}

    ~AudioControl() {
        std::unique_lock lock(m_state->mutex_);
        m_state->stop_ = true;
        m_state->wake_.notify_one();
        const bool busy = m_state->busy_;
        lock.unlock();
        if (busy) {
            m_thread.detach();
        } else {
            m_thread.join();
        }
    }

    Completion run(Clock::time_point deadline, Task task, std::function<void()> discard = {}) {
        std::unique_lock lock(m_state->mutex_);
        if (m_state->busy_) {
            return Completion::QUARANTINED;
        }
        if (Clock::now() < deadline) {
            m_state->tasks_.push_back(std::move(task));
            if (wait(lock, deadline) && m_state->completedAt_ <= deadline) {
                return Completion::DONE;
            }
        }
        // wait_until can observe a late completion if the caller was descheduled.
        // In either timeout race, cleanup owns the result before another call starts.
        if (discard) {
            enqueueCleanup(std::move(discard));
            m_state->abandoned_ = true;
            wake();
        }
        return Completion::TIMED_OUT;
    }

    // Even a quarantined thread owns the resources of subsequent closes.
    bool close(Clock::time_point deadline, std::function<void()> cleanup) {
        std::unique_lock lock(m_state->mutex_);
        enqueueCleanup(std::move(cleanup));
        return !m_state->busy_ && wait(lock, deadline);
    }

    bool isQuarantined() const {
        return m_state->abandoned_;
    }

  private:
    struct State {
        std::mutex mutex_;
        std::condition_variable wake_;
        std::condition_variable finished_;
        std::deque<Task> tasks_;
        std::atomic<bool> abandoned_ = false;
        bool busy_ = false;
        bool stop_ = false;
        Clock::time_point completedAt_{};

        void loop() {
            std::unique_lock lock(mutex_);
            for (;;) {
                wake_.wait(lock, [this] { return stop_ || !tasks_.empty(); });
                if (tasks_.empty()) {
                    return;
                }
                Task task = std::move(tasks_.front());
                tasks_.pop_front();
                lock.unlock();
                task(abandoned_);
                task = nullptr;
                lock.lock();
                if (tasks_.empty()) {
                    completedAt_ = Clock::now();
                    abandoned_ = false;
                    busy_ = false;
                    finished_.notify_one();
                }
            }
        }
    };
    std::shared_ptr<State> m_state = std::make_shared<State>();
    std::thread m_thread;

    void enqueueCleanup(std::function<void()> cleanup) {
        m_state->tasks_.emplace_back([cleanup = std::move(cleanup)](const auto &) { cleanup(); });
    }

    void wake() {
        m_state->busy_ = true;
        m_state->wake_.notify_one();
    }

    bool wait(std::unique_lock<std::mutex> &lock, Clock::time_point deadline) {
        wake();
        if (m_state->finished_.wait_until(lock, deadline, [this] { return !m_state->busy_; })) {
            return true;
        }
        m_state->abandoned_ = true;
        return false;
    }
};

} // namespace IRAudio::detail

#endif
