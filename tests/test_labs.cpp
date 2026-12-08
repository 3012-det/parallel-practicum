#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"
#include "practicum/network.h"
#include "practicum/paths.h"
#include "practicum/poisson.h"

#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <numeric>
#include <set>
#include <sstream>
#include <thread>

using namespace practicum;

TEST_CASE("очередь сохраняет все значения нескольких производителей")
{
    BoundedQueue<int> queue(2);
    std::thread a(
        [&]
        {
            for (int i = 0; i < 100; ++i)
                queue.push(i);
        });
    std::thread b(
        [&]
        {
            for (int i = 100; i < 200; ++i)
                queue.push(i);
        });
    std::set<int> values;
    std::thread consumer(
        [&]
        {
            while (auto v = queue.pop())
                values.insert(*v);
        });
    a.join();
    b.join();
    queue.close();
    consumer.join();
    CHECK(values.size() == 200);
    CHECK(queue.peak() <= 2);
    CHECK_FALSE(queue.push(201));
    CHECK_FALSE(queue.pop());
}

TEST_CASE("отмена разблокирует ожидающего производителя")
{
    BoundedQueue<int> queue(1);
    queue.push(1);
    std::atomic<bool> accepted{true};
    std::thread worker([&] { accepted = queue.push(2); });
    queue.close(true);
    worker.join();
    CHECK_FALSE(accepted);
    CHECK_THROWS_AS(BoundedQueue<int>(0), std::invalid_argument);
}

TEST_CASE("Пуассон проверен по двум точным решениям и ненулевой правой части")
{
    for (const auto problem : {"saddle", "quadratic"})
        for (const auto method : {"seq", "async", "block"})
            for (const int threads : {1, 4})
            {
                PoissonOptions o;
                o.n = 12;
                o.problem = problem;
                o.method = method;
                o.threads = threads;
                o.tolerance = 1e-7;
                const auto r = solve_poisson(o);
                CHECK(r.converged);
                CHECK(r.residual <= o.tolerance);
                CHECK(r.error < 1e-7);
                const int width = o.n + 2;
                CHECK(r.grid.front() ==
                      doctest::Approx(problem == std::string("saddle") ? 100 : 0));
                CHECK(r.grid[width - 1] ==
                      doctest::Approx(problem == std::string("saddle") ? -100 : 1));
            }
}

TEST_CASE("синусная задача показывает второй порядок по шагу")
{
    PoissonOptions o;
    o.problem = "sine";
    o.n = 15;
    o.tolerance = 1e-8;
    const auto coarse = solve_poisson(o);
    o.n = 31;
    const auto fine = solve_poisson(o);
    CHECK(coarse.converged);
    CHECK(fine.converged);
    CHECK(coarse.error / fine.error > 3.8);
    CHECK(coarse.error / fine.error < 4.2);
}

TEST_CASE("предел проходов и неверные параметры не маскируются")
{
    PoissonOptions o;
    o.max_iterations = 1;
    o.tolerance = 1e-14;
    CHECK_FALSE(solve_poisson(o).converged);
    o.n = 0;
    CHECK_THROWS_AS(solve_poisson(o), std::invalid_argument);
}

TEST_CASE("блочная волна 6.6 воспроизводит последовательный обход 6.1")
{
    for (const auto problem : {"saddle", "quadratic", "sine"})
        for (const int n : {1, 13, 24})
            for (const int b : {1, 5, 8, 16})
                for (const int p : {1, 2, 4})
                {
                    PoissonOptions o;
                    o.n = n;
                    o.problem = problem;
                    o.max_iterations = 7;
                    o.tolerance = 1e-14;
                    o.method = "seq";
                    const auto seq = solve_poisson(o);
                    o.method = "block";
                    o.block_size = b;
                    o.threads = p;
                    const auto block = solve_poisson(o);
                    CHECK(block.iterations == seq.iterations);
                    REQUIRE(block.grid.size() == seq.grid.size());
                    for (std::size_t k = 0; k < seq.grid.size(); ++k)
                        CHECK(block.grid[k] ==
                              doctest::Approx(seq.grid[k]).epsilon(1e-12));
                    CHECK(block.change == doctest::Approx(seq.change));
                    CHECK(block.residual == doctest::Approx(seq.residual));
                }
}

static std::vector<std::vector<std::int64_t>> floyd(const Graph& g)
{
    std::vector<std::vector<std::int64_t>> d(g.vertices,
                                             std::vector<std::int64_t>(g.vertices, infinity));
    for (int i = 0; i < g.vertices; ++i)
        d[i][i] = 0;
    for (const auto& e : g.edges)
        d[e.from][e.to] = std::min(d[e.from][e.to], e.weight);
    for (int k = 0; k < g.vertices; ++k)
        for (int i = 0; i < g.vertices; ++i)
            for (int j = 0; j < g.vertices; ++j)
                if (d[i][k] != infinity && d[k][j] != infinity)
                    d[i][j] = std::min(d[i][j], d[i][k] + d[k][j]);
    return d;
}

TEST_CASE("Джонсон совпадает с независимым Флойдом на графах с отрицательными рёбрами")
{
    for (unsigned seed = 1; seed <= 8; ++seed)
    {
        const auto g = generate_graph(12, 30, seed, true);
        const auto expected = floyd(g);
        const auto paths = johnson_reference(g);
        for (int s = 0; s < g.vertices; ++s)
            for (int t = 0; t < g.vertices; ++t)
            {
                CHECK(paths[s].distance[t] == expected[s][t]);
                const auto route = restore_path(paths[s], t);
                if (expected[s][t] == infinity)
                {
                    CHECK(route.empty());
                    continue;
                }
                REQUIRE_FALSE(route.empty());
                CHECK(route.front() == s);
                CHECK(route.back() == t);
                std::int64_t weight = 0;
                for (std::size_t k = 1; k < route.size(); ++k)
                {
                    auto edge =
                        std::find_if(g.edges.begin(), g.edges.end(), [&](const Edge& e)
                                     { return e.from == route[k - 1] && e.to == route[k]; });
                    REQUIRE(edge != g.edges.end());
                    weight += edge->weight;
                }
                CHECK(weight == expected[s][t]);
            }
    }
}

TEST_CASE("отрицательный цикл и недостижимые вершины")
{
    CHECK_THROWS(johnson_reference({3, {{0, 1, -2}, {1, 0, 1}}}));
    const auto paths = johnson_reference({3, {{0, 1, 2}}});
    CHECK(paths[0].distance[2] == infinity);
    CHECK(restore_path(paths[0], 2).empty());
    CHECK(johnson_reference({1, {}})[0].distance[0] == 0);
}

TEST_CASE("параллельная запись содержит каждую пару и корректный маршрут")
{
    const auto g = generate_graph(16, 55, 7, true);
    const auto expected = johnson_reference(g);
    const auto file = std::filesystem::temp_directory_path() / "practicum-test-paths.csv";
    for (const auto mode : {"sync", "async"})
    {
        const auto result = stream_paths(g, {4, 1, mode}, file.string());
        CHECK(result.records == 256);
        CHECK(result.queue_peak <= 1);
        std::ifstream input(file);
        std::string line;
        std::getline(input, line);
        std::set<std::pair<int, int>> seen;
        while (std::getline(input, line))
        {
            std::istringstream row(line);
            std::string a, b, d, route;
            std::getline(row, a, ',');
            std::getline(row, b, ',');
            std::getline(row, d, ',');
            std::getline(row, route);
            const int s = std::stoi(a), t = std::stoi(b);
            REQUIRE(seen.insert({s, t}).second);
            if (d == "inf")
            {
                CHECK(expected[s].distance[t] == infinity);
                CHECK(route.empty());
            }
            else
            {
                CHECK(std::stoll(d) == expected[s].distance[t]);
                std::istringstream vertices(route);
                std::vector<int> actual;
                int v;
                while (vertices >> v)
                    actual.push_back(v);
                CHECK(actual == restore_path(expected[s], t));
            }
        }
        CHECK(seen.size() == 256);
    }
    std::filesystem::remove(file);
}

TEST_CASE("ошибка писателя отменяет очередь без зависания")
{
    if (std::filesystem::exists("/dev/full"))
        CHECK_THROWS(stream_paths(generate_graph(32, 128, 1), {4, 1, "async"}, "/dev/full"));
    CHECK_THROWS(stream_paths({2, {{0, 3, 1}}}, {2, 1, "none"}, ""));
}

TEST_CASE("один вычислитель без очереди совпадает с прямой формулой")
{
    NetworkOptions o;
    o.mode = "blocking";
    o.workers = 1;
    o.records = 101;
    o.batch = 8;
    const auto r = simulate_network(o);
    const double expected = o.records * o.compute_per_record + 13 * (o.latency_in + o.latency_out) +
                            o.records * (o.input_bytes / o.rate_in + o.output_bytes / o.rate_out);
    CHECK(r.model_seconds == doctest::Approx(expected));
    CHECK(r.completed == 101);
    CHECK(r.packets == 13);
}

TEST_CASE("идеальная сбалансированная модель имеет полную занятость")
{
    NetworkOptions o;
    o.mode = "ideal";
    o.records = 128;
    o.workers = 4;
    o.batch = 8;
    const auto r = simulate_network(o);
    CHECK(r.utilization == doctest::Approx(1));
    CHECK(r.model_seconds == doctest::Approx(o.records * o.compute_per_record / o.workers));
    CHECK(r.channel_seconds == 0);
}

TEST_CASE("очереди ограничены и сохраняют все задания при разных параметрах")
{
    for (const int p : {1, 3, 8})
        for (const int m : {1, 7, 200})
            for (const int q : {1, 3})
            {
                NetworkOptions o;
                o.records = 101;
                o.workers = p;
                o.batch = m;
                o.capacity = q;
                o.jitter = 0.4;
                std::set<std::size_t> received;
                bool duplicate = false;
                const auto r = simulate_network(o,
                                                [&](const Event& e)
                                                {
                                                    if (e.name == "send_done" &&
                                                        !received.insert(e.item).second)
                                                        duplicate = true;
                                                });
                CHECK_FALSE(duplicate);
                CHECK(r.completed == 101);
                CHECK(received.size() == static_cast<std::size_t>(r.packets));
                CHECK(r.input_peak <= q);
                CHECK(r.output_peak <= q);
                CHECK(r.utilization >= 0);
                CHECK(r.utilization <= 1 + 1e-12);
                CHECK(r.channel_seconds <= r.model_seconds + 1e-12);
                for (int w = 0; w < p; ++w)
                    CHECK(r.worker_useful[w] + r.worker_input_wait[w] + r.worker_output_wait[w] +
                              r.worker_queue[w] + r.worker_tail[w] ==
                          doctest::Approx(r.model_seconds));
            }
}

TEST_CASE("очередь перекрывает передачу и полезная работа не зависит от пакетов")
{
    NetworkOptions o;
    o.workers = 1;
    o.records = 128;
    o.batch = 8;
    o.compute_per_record = 0.001;
    o.mode = "blocking";
    const auto baseline = simulate_network(o);
    o.mode = "queued";
    const auto queued = simulate_network(o);
    CHECK(queued.model_seconds < baseline.model_seconds);
    CHECK(queued.useful_seconds == doctest::Approx(baseline.useful_seconds));
    CHECK(queued.channel_seconds == doctest::Approx(baseline.channel_seconds));
    o.jitter = 0.4;
    const auto a = simulate_network(o);
    o.batch = 13;
    const auto b = simulate_network(o);
    CHECK(a.useful_seconds == doctest::Approx(b.useful_seconds));
    o.rate_in = 0;
    CHECK_THROWS(simulate_network(o));
}

TEST_CASE("сценарий отвергает повторные и неизвестные параметры")
{
    const auto path = std::filesystem::temp_directory_path() / "practicum-invalid.case";
    {
        std::ofstream f(path);
        f << "n=4\nn=8\n";
    }
    CHECK_THROWS(Config(path.string()));
    {
        std::ofstream f(path);
        f << "typo=4\n";
    }
    CHECK_THROWS(Config(path.string()).allow({"n"}));
    {
        std::ofstream f(path);
        f << "n=4x\n";
    }
    CHECK_THROWS(Config(path.string()).integer("n", 1));
    std::filesystem::remove(path);
}
