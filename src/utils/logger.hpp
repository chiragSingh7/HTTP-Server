#pragma once

#include <chrono>
#include <format>
#include <iostream>
#include <mutex>
#include <string_view>

namespace utils {

class Logger {
public:
    static void info(std::string_view msg) { log("INFO", msg); }
    static void warn(std::string_view msg) { log("WARN", msg); }
    static void error(std::string_view msg) { log("ERROR", msg); }

private:
    static void log(std::string_view level, std::string_view msg) {
        const auto now = std::chrono::system_clock::now();
        const auto t = std::chrono::system_clock::to_time_t(now);
        std::tm tm_buf{};
        localtime_s(&tm_buf, &t);

        std::lock_guard lock(mutex_);
        std::cerr << std::format("[{}] {:04d}-{:02d}-{:02d} {:02d}:{:02d}:{:02d} {}\n",
                                 level,
                                 tm_buf.tm_year + 1900,
                                 tm_buf.tm_mon + 1,
                                 tm_buf.tm_mday,
                                 tm_buf.tm_hour,
                                 tm_buf.tm_min,
                                 tm_buf.tm_sec,
                                 msg);
    }

    inline static std::mutex mutex_;
};

}  // namespace utils
