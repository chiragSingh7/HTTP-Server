#pragma once

#include "threading/thread_pool.hpp"

#include <deque>
#include <functional>
#include <mutex>

namespace threading {

// Serializes tasks per client — packet handlers run in order per strand.
class Strand {
public:
    explicit Strand(ThreadPool& pool);

    void post(std::function<void()> task);

private:
    void drain();

    ThreadPool& pool_;
    std::mutex mutex_;
    std::deque<std::function<void()>> tasks_;
    bool running_{false};
};

}  // namespace threading
