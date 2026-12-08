#ifndef THREADTASK_H
#define THREADTASK_H

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

class TaskThread;

struct TaskState
{
    std::atomic<bool>       stop{false};
    std::atomic<bool>       running{false};
    std::mutex              mtx;
    std::condition_variable cond;
};

class StopToken
{
public:
    StopToken() : s_(std::make_shared<TaskState>()) {}
    explicit StopToken(std::shared_ptr<TaskState> s) : s_(std::move(s)) {}

    bool requested() const { return s_->stop.load(std::memory_order_acquire); }

    void request() const
    {
        {
            std::lock_guard<std::mutex> l(s_->mtx);
            s_->stop.store(true, std::memory_order_release);
        }
        s_->cond.notify_all();
    }

    bool sleepFor(std::chrono::milliseconds d) const
    {
        if (requested())
            return true;
        std::unique_lock<std::mutex> l(s_->mtx);
        return s_->cond.wait_for(l, d, [this] { return requested(); });
    }

private:
    std::shared_ptr<TaskState> s_;
};

class TaskThread
{
public:
    typedef std::function<void(const StopToken &)> Func;

    explicit TaskThread(Func f)
        :func_(std::move(f)), sta_(std::make_shared<TaskState>()) {}

    ~TaskThread()
    {
        if (!taskStop()) {
            std::fprintf(stderr, "[TaskThread] destroyed while still running: detach, "
                                 "captured resources may already be dangling\n");
            if (thd_.joinable())
                thd_.detach();
        }
    }

    TaskThread(const TaskThread &) = delete;
    TaskThread &operator=(const TaskThread &) = delete;

    bool taskStart()
    {
        if (isRunning()) {
            std::fprintf(stderr, "[TaskThread] taskStart: previous task still running, "
                                 "refused (new task NOT started)\n");
            return false;
        }
        if (thd_.joinable())
            thd_.join();

        sta_ = std::make_shared<TaskState>();
        sta_->running.store(true, std::memory_order_release);

        std::shared_ptr<TaskState> st   = sta_;
        Func                       body = func_;

        thd_ = std::thread([st, body] {
            {
                StopToken tok(st);
                if (body)
                    body(tok);
            }
            {
                std::lock_guard<std::mutex> l(st->mtx);
                st->running.store(false, std::memory_order_release);
            }
            st->cond.notify_all();
        });
        return true;
    }

    bool taskStop(std::chrono::milliseconds deadline = std::chrono::milliseconds(2000))
    {
        if (!thd_.joinable())
            return true;

        std::shared_ptr<TaskState> st = sta_;

        if (!st->running.load(std::memory_order_acquire)) {
            thd_.join();
            return true;
        }

        {
            std::lock_guard<std::mutex> l(st->mtx);
            st->stop.store(true, std::memory_order_release);
        }
        st->cond.notify_all();

        if (!waitForExit(st, deadline))
            return false;

        thd_.join();
        return true;
    }

    bool waitStopped(std::chrono::milliseconds deadline = std::chrono::milliseconds(2000))
    {
        if (!thd_.joinable())
            return true;

        std::shared_ptr<TaskState> st = sta_;
        if (!st->running.load(std::memory_order_acquire)) {
            thd_.join();
            return true;
        }
        if (!waitForExit(st, deadline))
            return false;

        thd_.join();
        return true;
    }

    bool isRunning() const { return sta_->running.load(std::memory_order_acquire); }

private:
    static bool waitForExit(const std::shared_ptr<TaskState> &st,
                            std::chrono::milliseconds deadline)
    {
        std::unique_lock<std::mutex> l(st->mtx);
        return st->cond.wait_for(l, deadline, [&st] {
            return !st->running.load(std::memory_order_acquire);
        });
    }

    Func                       func_;
    std::shared_ptr<TaskState> sta_;
    std::thread                thd_;
};

#endif // THREADTASK_H
