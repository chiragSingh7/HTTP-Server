#include "threading/task_queue.hpp"

namespace threading {

void TaskQueue::push(Task task) {
    {
        std::lock_guard lock(mutex_);
        if (stopped_) {
            return;
        }
        tasks_.push_back(std::move(task));
    }
    cv_.notify_one();
}

std::optional<TaskQueue::Task> TaskQueue::pop_wait() {
    std::unique_lock lock(mutex_);
    cv_.wait(lock, [this] { return stopped_ || !tasks_.empty(); });

    if (tasks_.empty()) {
        return std::nullopt;
    }

    Task task = std::move(tasks_.front());
    tasks_.pop_front();
    return task;
}

void TaskQueue::shutdown() {
    {
        std::lock_guard lock(mutex_);
        stopped_ = true;
    }
    cv_.notify_all();
}

std::size_t TaskQueue::size() const {
    std::lock_guard lock(mutex_);
    return tasks_.size();
}

}  // namespace threading
