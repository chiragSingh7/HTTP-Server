#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>

namespace threading {

class TaskQueue {
public:
    using Task = std::function<void()>;

    void push(Task task);
    [[nodiscard]] std::optional<Task> pop_wait();
    void shutdown();
    [[nodiscard]] std::size_t size() const;

private:
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<Task> tasks_;
    bool stopped_{false};
};

}  // namespace threading
