#include "threading/thread_pool.hpp"

namespace threading {

ThreadPool::ThreadPool(const std::size_t thread_count)
    : thread_count_(thread_count == 0 ? 1 : thread_count) {}

ThreadPool::~ThreadPool() { stop(); }

void ThreadPool::start() {
    if (started_) {
        return;
    }

    started_ = true;
    workers_.reserve(thread_count_);

    for (std::size_t i = 0; i < thread_count_; ++i) {
        workers_.emplace_back([this] { worker_loop(); });
    }
}

void ThreadPool::stop() {
    if (!started_) {
        return;
    }

    queue_.shutdown();

    for (auto& worker : workers_) {
        if (worker.joinable()) {
            worker.join();
        }
    }

    workers_.clear();
    started_ = false;
}

void ThreadPool::submit(TaskQueue::Task task) {
    if (!started_) {
        return;
    }
    queue_.push(std::move(task));
}

void ThreadPool::worker_loop() {
    while (true) {
        auto task = queue_.pop_wait();
        if (!task.has_value()) {
            return;
        }
        (*task)();
    }
}

}  // namespace threading
