#pragma once

#include <algorithm>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace practicum
{
struct Event
{
    std::string name;
    int worker = -1;
    std::size_t item = 0;
    double time = 0;
    std::string scope{};
};

// Время события: секунды от начала опыта; у модели сети время виртуальное.
using Observer = std::function<void(const Event&)>;

class Config
{
public:
    explicit Config(const std::string& path);
    std::string text(const std::string& key, const std::string& fallback) const;
    int integer(const std::string& key, int fallback) const;
    double number(const std::string& key, double fallback) const;
    std::vector<int> integers(const std::string& key, const std::vector<int>& fallback) const;
    void allow(const std::vector<std::string>& keys) const;

private:
    std::map<std::string, std::string> values_;
};

double median(std::vector<double> values);
double wall_time();

template <class T> class BoundedQueue
{
public:
    explicit BoundedQueue(std::size_t capacity) : capacity_(capacity)
    {
        if (capacity == 0)
            throw std::invalid_argument("вместимость очереди должна быть положительной");
    }

    bool push(T value)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        space_.wait(lock, [&] { return closed_ || items_.size() < capacity_; });
        if (closed_)
            return false;
        items_.push_back(std::move(value));
        peak_ = std::max(peak_, items_.size());
        ready_.notify_one();
        return true;
    }

    std::optional<T> pop()
    {
        std::unique_lock<std::mutex> lock(mutex_);
        ready_.wait(lock, [&] { return closed_ || !items_.empty(); });
        if (items_.empty())
            return std::nullopt;
        T value = std::move(items_.front());
        items_.pop_front();
        space_.notify_one();
        return value;
    }

    // close разрешает дописать очередь; cancel отбрасывает остаток при ошибке.
    void close(bool cancel = false)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        closed_ = true;
        if (cancel)
            items_.clear();
        ready_.notify_all();
        space_.notify_all();
    }

    std::size_t peak() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return peak_;
    }

private:
    std::size_t capacity_, peak_ = 0;
    bool closed_ = false;
    std::deque<T> items_;
    mutable std::mutex mutex_;
    std::condition_variable ready_, space_;
};
} // namespace practicum
