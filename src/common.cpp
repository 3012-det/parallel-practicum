#include "practicum/common.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace practicum
{
namespace
{
std::string trim(std::string s)
{
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
}
} // namespace

Config::Config(const std::string& path)
{
    std::ifstream input(path);
    if (!input)
        throw std::runtime_error("не открыт сценарий: " + path);
    std::string line;
    while (std::getline(input, line))
    {
        line = trim(line.substr(0, line.find('#')));
        if (line.empty())
            continue;
        const auto pos = line.find('=');
        if (pos == std::string::npos)
            throw std::runtime_error("ожидается имя = значение: " + line);
        const auto key = trim(line.substr(0, pos));
        const auto value = trim(line.substr(pos + 1));
        if (key.empty() || value.empty() || !values_.emplace(key, value).second)
            throw std::runtime_error("пустой или повторный параметр: " + key);
    }
}
std::string Config::text(const std::string& key, const std::string& fallback) const
{
    const auto it = values_.find(key);
    return it == values_.end() ? fallback : it->second;
}
int Config::integer(const std::string& key, int fallback) const
{
    const auto value = text(key, std::to_string(fallback));
    std::size_t end = 0;
    const int result = std::stoi(value, &end);
    if (end != value.size())
        throw std::invalid_argument("не целое число: " + key);
    return result;
}
double Config::number(const std::string& key, double fallback) const
{
    std::ostringstream default_value;
    default_value.precision(17);
    default_value << fallback;
    const auto value = text(key, default_value.str());
    std::size_t end = 0;
    const double result = std::stod(value, &end);
    if (end != value.size() || !std::isfinite(result))
        throw std::invalid_argument("не конечное число: " + key);
    return result;
}
std::vector<int> Config::integers(const std::string& key, const std::vector<int>& fallback) const
{
    if (!values_.count(key))
        return fallback;
    std::istringstream stream(values_.at(key));
    std::vector<int> result;
    std::string part;
    while (std::getline(stream, part, ','))
    {
        part = trim(part);
        std::size_t end = 0;
        const int value = std::stoi(part, &end);
        if (end != part.size())
            throw std::invalid_argument("неверный список: " + key);
        result.push_back(value);
    }
    if (result.empty())
        throw std::invalid_argument("пустой список: " + key);
    return result;
}
void Config::allow(const std::vector<std::string>& keys) const
{
    for (const auto& entry : values_)
        if (std::find(keys.begin(), keys.end(), entry.first) == keys.end())
            throw std::invalid_argument("неизвестный параметр: " + entry.first);
}
double median(std::vector<double> values)
{
    if (values.empty())
        throw std::invalid_argument("нет измерений");
    std::sort(values.begin(), values.end());
    return (values[(values.size() - 1) / 2] + values[values.size() / 2]) / 2;
}
double wall_time()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}
} // namespace practicum
