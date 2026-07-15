#pragma once

#include "threading/task_queue.hpp"

#include <cstddef>
#include <functional>
#include <thread>
#include <vector>

namespace threading {

class ThreadPool {
public:
    explicit ThreadPool(std::size_t thread_count);
    ~ThreadPool();

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    void start();
    void stop();

    void submit(TaskQueue::Task task);
    [[nodiscard]] std::size_t worker_count() const noexcept { return workers_.size(); }
    [[nodiscard]] std::size_t pending_tasks() const { return queue_.size(); }

private:
    void worker_loop();

    std::size_t thread_count_;
    TaskQueue queue_;
    std::vector<std::thread> workers_;
    bool started_{false};
};

}  // namespace threading
