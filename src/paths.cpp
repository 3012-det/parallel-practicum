#include "practicum/paths.h"

#include <atomic>
#include <fstream>
#include <numeric>
#include <queue>
#include <random>
#include <set>
#include <sstream>
#include <thread>

namespace practicum
{
namespace
{
using Adjacency = std::vector<std::vector<std::pair<int, std::int64_t>>>;
struct Prepared
{
    Adjacency adjacent;
    std::vector<std::int64_t> potential;
};

Prepared prepare(const Graph& g)
{
    if (g.vertices < 1 || g.vertices > 10000 || g.edges.size() > 2000000)
        throw std::invalid_argument("неверный размер графа");
    for (const auto& e : g.edges)
        if (e.from < 0 || e.to < 0 || e.from >= g.vertices || e.to >= g.vertices ||
            e.weight < -1000000000 || e.weight > 1000000000)
            throw std::invalid_argument("неверное ребро графа");
    Prepared p{Adjacency(g.vertices), std::vector<std::int64_t>(g.vertices, 0)};
    // Нулевые расстояния эквивалентны добавлению общего источника.
    for (int pass = 0; pass < g.vertices; ++pass)
    {
        bool changed = false;
        for (const auto& e : g.edges)
            if (p.potential[e.to] > p.potential[e.from] + e.weight)
            {
                // Без отрицательного цикла кратчайший простой путь имеет не более n-1 рёбер.
                if (p.potential[e.from] + e.weight < -1000000000LL * g.vertices)
                    throw std::runtime_error("граф содержит отрицательный цикл");
                p.potential[e.to] = p.potential[e.from] + e.weight;
                changed = true;
            }
        if (!changed)
            break;
        if (pass == g.vertices - 1)
            throw std::runtime_error("граф содержит отрицательный цикл");
    }
    for (const auto& e : g.edges)
        p.adjacent[e.from].push_back({e.to, e.weight + p.potential[e.from] - p.potential[e.to]});
    return p;
}

SourcePaths dijkstra(const Prepared& g, int source)
{
    SourcePaths p{source, std::vector<std::int64_t>(g.adjacent.size(), infinity),
                  std::vector<int>(g.adjacent.size(), -1)};
    using Node = std::pair<std::int64_t, int>;
    std::priority_queue<Node, std::vector<Node>, std::greater<Node>> queue;
    p.distance[source] = 0;
    queue.push({0, source});
    while (!queue.empty())
    {
        const auto [distance, u] = queue.top();
        queue.pop();
        if (distance != p.distance[u])
            continue;
        for (const auto& [v, w] : g.adjacent[u])
            if (p.distance[v] > distance + w)
            {
                p.distance[v] = distance + w;
                p.previous[v] = u;
                queue.push({p.distance[v], v});
            }
    }
    for (std::size_t v = 0; v < p.distance.size(); ++v)
        if (p.distance[v] != infinity)
            p.distance[v] += g.potential[v] - g.potential[source];
    return p;
}
} // namespace

Graph read_graph(const std::string& path)
{
    std::ifstream input(path);
    int n = 0, m = 0;
    if (!(input >> n >> m) || n < 1 || n > 10000 || m < 0 || m > 2000000)
        throw std::runtime_error("неверный заголовок графа");
    Graph g{n, {}};
    for (int i = 0; i < m; ++i)
    {
        Edge e{};
        if (!(input >> e.from >> e.to >> e.weight))
            throw std::runtime_error("недостаточно рёбер в файле");
        g.edges.push_back(e);
    }
    std::string extra;
    if (input >> extra)
        throw std::runtime_error("лишние данные после рёбер");
    prepare(g);
    return g;
}
Graph generate_graph(int n, int m, unsigned seed, bool negative)
{
    if (n < 1 || n > 10000 || m < 0 || m > 2000000 ||
        static_cast<long long>(m) > static_cast<long long>(n) * (n - 1))
        throw std::invalid_argument("неверные параметры генератора графа");
    std::mt19937 random(seed);
    std::vector<int> potential(n);
    for (auto& v : potential)
        v = negative ? static_cast<int>(random() % 41) - 20 : 0;
    Graph g{n, {}};
    std::set<std::pair<int, int>> used;
    while (static_cast<int>(g.edges.size()) < m)
    {
        const int a = random() % n, b = random() % n;
        if (a != b && used.insert({a, b}).second)
            g.edges.push_back(
                {a, b, 1 + static_cast<int>(random() % 20) + potential[b] - potential[a]});
    }
    return g;
}
std::vector<int> restore_path(const SourcePaths& p, int target)
{
    if (target < 0 || static_cast<std::size_t>(target) >= p.distance.size())
        throw std::invalid_argument("неверная конечная вершина");
    if (p.distance[target] == infinity)
        return {};
    std::vector<int> result;
    for (int v = target; v != -1; v = p.previous.at(v))
    {
        result.push_back(v);
        if (v == p.source)
        {
            std::reverse(result.begin(), result.end());
            return result;
        }
        if (result.size() > p.distance.size())
            break;
    }
    throw std::runtime_error("повреждена цепочка предшественников");
}
std::vector<SourcePaths> johnson_reference(const Graph& g)
{
    const auto prepared = prepare(g);
    std::vector<SourcePaths> result;
    for (int s = 0; s < g.vertices; ++s)
        result.push_back(dijkstra(prepared, s));
    return result;
}

PathsResult stream_paths(const Graph& g, const PathsOptions& o, const std::string& filename,
                         const Observer& observe)
{
    if (o.threads < 1 || o.threads > 256 || o.queue_capacity == 0 ||
        (o.output_mode != "async" && o.output_mode != "sync" && o.output_mode != "none"))
        throw std::invalid_argument("неверные параметры поиска путей");
    const double start = wall_time();
    const auto prepared = prepare(g);
    std::ofstream output;
    if (o.output_mode != "none")
    {
        output.exceptions(std::ios::badbit | std::ios::failbit);
        output.open(filename);
        output << "source,target,distance,path\n";
    }
    PathsResult result;
    BoundedQueue<SourcePaths> queue(o.queue_capacity);
    std::atomic<int> next{0}, active{0};
    std::atomic<bool> failed{false};
    std::mutex error_mutex, write_mutex, observer_mutex, stats_mutex;
    std::exception_ptr error;
    auto fail = [&]
    {
        std::lock_guard<std::mutex> lock(error_mutex);
        if (!error)
            error = std::current_exception();
        failed = true;
        queue.close(true);
    };
    auto event = [&](const char* name, int worker, int source)
    {
        if (observe)
        {
            std::lock_guard<std::mutex> lock(observer_mutex);
            observe({name, worker, static_cast<std::size_t>(source), wall_time() - start});
        }
    };
    auto write = [&](const SourcePaths& p)
    {
        for (int target = 0; target < g.vertices; ++target)
        {
            output << p.source << ',' << target << ',';
            if (p.distance[target] == infinity)
                output << "inf,";
            else
            {
                output << p.distance[target] << ',';
                const auto route = restore_path(p, target);
                for (std::size_t k = 0; k < route.size(); ++k)
                    output << (k ? " " : "") << route[k];
            }
            output << '\n';
            ++result.records;
        }
        output.flush(); // Готовый блок передан ОС, fsync здесь не выполняется.
        if (result.first_write < 0)
            result.first_write = wall_time() - start;
        result.overlapped = result.overlapped || active.load() > 0;
        event("source_written", -1, p.source);
    };
    std::thread writer;
    std::vector<std::thread> workers;
    try
    {
        if (o.output_mode == "async")
            writer = std::thread(
                [&]
                {
                    try
                    {
                        while (auto p = queue.pop())
                            write(*p);
                    }
                    catch (...)
                    {
                        fail();
                    }
                });
        for (int worker = 0; worker < o.threads; ++worker)
            workers.emplace_back(
                [&, worker]
                {
                    try
                    {
                        while (!failed)
                        {
                            const int source = next++;
                            if (source >= g.vertices)
                                break;
                            ++active;
                            event("source_started", worker, source);
                            const double begin = wall_time();
                            auto p = dijkstra(prepared, source);
                            const double elapsed = wall_time() - begin;
                            --active;
                            {
                                std::lock_guard<std::mutex> lock(stats_mutex);
                                result.source_seconds += elapsed;
                                result.compute_finished =
                                    std::max(result.compute_finished, wall_time() - start);
                            }
                            event("source_ready", worker, source);
                            if (o.output_mode == "async")
                            {
                                if (!queue.push(std::move(p)))
                                    break;
                            }
                            else if (o.output_mode == "sync")
                            {
                                std::lock_guard<std::mutex> lock(write_mutex);
                                write(p);
                            }
                        }
                    }
                    catch (...)
                    {
                        fail();
                    }
                });
    }
    catch (...)
    {
        fail();
    }
    for (auto& worker : workers)
        worker.join();
    queue.close();
    if (writer.joinable())
        writer.join();
    if (error)
        std::rethrow_exception(error);
    if (output.is_open())
        output.close();
    result.queue_peak = queue.peak();
    result.seconds = wall_time() - start;
    return result;
}
} // namespace practicum
