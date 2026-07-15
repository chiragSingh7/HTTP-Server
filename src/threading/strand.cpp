#include "threading/strand.hpp"

namespace threading {

Strand::Strand(ThreadPool& pool) : pool_(pool) {}

void Strand::post(std::function<void()> task) {
    bool schedule = false;

    {
        std::lock_guard lock(mutex_);
        tasks_.push_back(std::move(task));
        if (!running_) {
            running_ = true;
            schedule = true;
        }
    }

    if (schedule) {
        pool_.submit([this] { drain(); });
    }
}

void Strand::drain() {
    while (true) {
        std::function<void()> task;

        {
            std::lock_guard lock(mutex_);
            if (tasks_.empty()) {
                running_ = false;
                return;
            }
            task = std::move(tasks_.front());
            tasks_.pop_front();
        }

        task();
    }
}

}  // namespace threading
