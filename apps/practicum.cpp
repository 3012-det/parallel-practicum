#include "practicum/network.h"
#include "practicum/paths.h"
#include "practicum/poisson.h"

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace fs = std::filesystem;
using namespace practicum;

namespace
{
void positive_list(const std::vector<int>& values, int maximum)
{
    for (const int value : values)
        if (value < 1 || value > maximum)
            throw std::invalid_argument("параметр списка вне допустимого диапазона");
}
std::ofstream csv_file(const fs::path& path)
{
    if (fs::exists(path))
        throw std::runtime_error("файл результатов уже существует: " + path.string());
    std::ofstream file(path);
    file.exceptions(std::ios::failbit | std::ios::badbit);
    file << std::setprecision(17);
    return file;
}

void poisson(const Config& c, const fs::path& dir, bool bench, const Observer& observer)
{
    c.allow({"n", "threads", "repeats", "tolerance", "problem", "stop", "max_iterations", "seed", "block_size"});
    const auto sizes = c.integers("n", {32});
    const auto threads = c.integers("threads", {1, 4});
    positive_list(sizes, 4096);
    positive_list(threads, 256);
    const int repeats = bench ? c.integer("repeats", 3) : 1;
    if (repeats < 1 || repeats > 100)
        throw std::invalid_argument("неверное число повторов");
    auto csv = csv_file(dir / "poisson.csv");
    csv << "method,n,threads,run,iterations,seconds,max_change,max_error,max_residual,converged\n";
    std::cout << "метод сетка потоки время_с ускорение ошибка невязка\n";
    for (const int n : sizes)
    {
        double baseline = 0;
        std::vector<std::string> methods{"seq", "async"};
        const int block_size = c.integer("block_size", 0);
        if (block_size < 0 || block_size > 4096)
            throw std::invalid_argument("неверный размер блока");
        if (block_size > 0)
            methods.push_back("block");
        for (const std::string& method : methods)
            for (const int p : (method == "seq" ? std::vector<int>{1} : threads))
            {
                PoissonOptions o;
                o.n = n;
                o.threads = p;
                o.method = method;
                if (block_size > 0)
                    o.block_size = block_size;
                o.problem = c.text("problem", "saddle");
                o.stop = c.text("stop", "residual");
                o.tolerance = c.number("tolerance", 1e-4);
                o.max_iterations = c.integer("max_iterations", 200000);
                o.seed = static_cast<unsigned>(c.integer("seed", 2026));
                auto warm = o;
                warm.n = std::min(n, 8);
                warm.tolerance = 1e-3;
                solve_poisson(warm);
                std::vector<double> times;
                double error = 0, residual = 0;
                for (int run = 1; run <= repeats; ++run)
                {
                    const auto scope = method + "_n" + std::to_string(n) + "_p" +
                                       std::to_string(p) + "_r" + std::to_string(run);
                    Observer scoped;
                    if (observer)
                        scoped = [&](Event e)
                        {
                            e.scope = scope;
                            observer(e);
                        };
                    const auto r = solve_poisson(o, scoped);
                    csv << method << ',' << n << ',' << p << ',' << run << ',' << r.iterations
                        << ',' << r.seconds << ',' << r.change << ',' << r.error << ','
                        << r.residual << ',' << r.converged << '\n';
                    csv.flush();
                    if (!r.converged)
                        throw std::runtime_error("задача Пуассона не достигла критерия остановки");
                    times.push_back(r.seconds);
                    error = std::max(error, r.error);
                    residual = std::max(residual, r.residual);
                }
                const double seconds = median(times);
                if (method == "seq")
                    baseline = seconds;
                std::cout << method << ' ' << n << ' ' << p << ' ' << seconds << ' '
                          << baseline / seconds << ' ' << error << ' ' << residual << std::endl;
            }
    }
}

void paths(const Config& c, const fs::path& dir, bool bench, const Observer& observer)
{
    c.allow({"vertices", "edges_per_vertex", "threads", "repeats", "queue_capacity", "seed",
             "negative", "graph_file"});
    const auto sizes = c.integers("vertices", {64});
    const auto threads = c.integers("threads", {1, 4});
    positive_list(sizes, 10000);
    positive_list(threads, 256);
    const int repeats = bench ? c.integer("repeats", 3) : 1;
    const int capacity = c.integer("queue_capacity", 4);
    const int degree = c.integer("edges_per_vertex", 6);
    if (repeats < 1 || repeats > 100 || capacity < 1 || degree < 0 || degree > 1000)
        throw std::invalid_argument("неверные параметры опыта с графом");
    auto csv = csv_file(dir / "paths.csv");
    csv << "vertices,edges,mode,threads,run,total_seconds,compute_finished_s,first_write_s,source_"
           "seconds,records,queue_peak,overlapped\n";
    std::cout << "вершин режим потоки время_с запись_во_время_вычислений\n";
    for (const int n : sizes)
    {
        const auto file = c.text("graph_file", "");
        const auto g = file.empty()
                           ? generate_graph(n, std::min(n * degree, n * (n - 1)),
                                            c.integer("seed", 2026), c.integer("negative", 1) != 0)
                           : read_graph(file);
        for (const std::string mode : {"none", "sync", "async"})
            for (const int p : threads)
            {
                std::vector<double> times;
                bool overlapped = false;
                for (int run = 1; run <= repeats; ++run)
                {
                    const std::string name = "routes_" + std::to_string(n) + "_" + mode + "_p" +
                                             std::to_string(p) + "_r" + std::to_string(run) +
                                             ".csv";
                    Observer scoped;
                    if (observer)
                        scoped = [&](Event e)
                        {
                            e.scope = name;
                            observer(e);
                        };
                    const auto r = stream_paths(g, {p, static_cast<std::size_t>(capacity), mode},
                                                (dir / name).string(), scoped);
                    csv << g.vertices << ',' << g.edges.size() << ',' << mode << ',' << p << ','
                        << run << ',' << r.seconds << ',' << r.compute_finished << ','
                        << r.first_write << ',' << r.source_seconds << ',' << r.records << ','
                        << r.queue_peak << ',' << r.overlapped << '\n';
                    csv.flush();
                    times.push_back(r.seconds);
                    overlapped = overlapped || r.overlapped;
                }
                std::cout << g.vertices << ' ' << mode << ' ' << p << ' ' << median(times) << ' '
                          << (overlapped ? "да" : "нет") << std::endl;
            }
        if (!file.empty())
            break;
    }
}

void network(const Config& c, const fs::path& dir, const Observer& observer)
{
    c.allow({"records", "workers", "batch", "capacity", "input_bytes", "output_bytes", "latency_in",
             "latency_out", "rate_in", "rate_out", "compute_per_record", "take_cost", "put_cost",
             "jitter", "seed"});
    const auto workers = c.integers("workers", {1, 4});
    const auto batches = c.integers("batch", {1, 8, 32});
    const auto capacities = c.integers("capacity", {4});
    positive_list(workers, 10000);
    positive_list(batches, 10000000);
    positive_list(capacities, 10000000);
    auto csv = csv_file(dir / "network.csv");
    csv << "mode,workers,batch,capacity,records,model_seconds,useful_seconds,utilization,idle_"
           "fraction,channel_seconds,queue_seconds,completed,packets,input_peak,output_peak\n";
    auto per_worker = csv_file(dir / "workers.csv");
    per_worker << "mode,workers,batch,capacity,worker,useful_seconds,input_wait_s,output_wait_s,"
                  "queue_s,tail_s,utilization\n";
    std::cout << "режим вычислители пакет очередь модельное_время_с занятость\n";
    for (const int p : workers)
        for (const int m : batches)
            for (const int q : capacities)
                for (const std::string mode : {"ideal", "blocking", "queued"})
                {
                    NetworkOptions o;
                    o.mode = mode;
                    o.records = c.integer("records", 2048);
                    o.workers = p;
                    o.batch = m;
                    o.capacity = q;
                    o.input_bytes = c.integer("input_bytes", 64);
                    o.output_bytes = c.integer("output_bytes", 16);
                    o.latency_in = c.number("latency_in", 0.002);
                    o.latency_out = c.number("latency_out", 0.002);
                    o.rate_in = c.number("rate_in", 2000000);
                    o.rate_out = c.number("rate_out", 2000000);
                    o.compute_per_record = c.number("compute_per_record", 0.0002);
                    o.take_cost = c.number("take_cost", 0.00001);
                    o.put_cost = c.number("put_cost", 0.00001);
                    o.jitter = c.number("jitter", 0);
                    o.seed = c.integer("seed", 2026);
                    const auto scope = mode + "_p" + std::to_string(p) + "_m" + std::to_string(m) +
                                       "_q" + std::to_string(q);
                    Observer scoped;
                    if (observer)
                        scoped = [&](Event e)
                        {
                            e.scope = scope;
                            observer(e);
                        };
                    const auto r = simulate_network(o, scoped);
                    csv << mode << ',' << p << ',' << m << ',' << q << ',' << o.records << ','
                        << r.model_seconds << ',' << r.useful_seconds << ',' << r.utilization << ','
                        << r.idle_fraction << ',' << r.channel_seconds << ',' << r.queue_seconds
                        << ',' << r.completed << ',' << r.packets << ',' << r.input_peak << ','
                        << r.output_peak << '\n';
                    for (int w = 0; w < p; ++w)
                        per_worker << mode << ',' << p << ',' << m << ',' << q << ',' << w << ','
                                   << r.worker_useful[w] << ',' << r.worker_input_wait[w] << ','
                                   << r.worker_output_wait[w] << ',' << r.worker_queue[w] << ','
                                   << r.worker_tail[w] << ','
                                   << r.worker_useful[w] / r.model_seconds << '\n';
                    std::cout << mode << ' ' << p << ' ' << m << ' ' << q << ' ' << r.model_seconds
                              << ' ' << r.utilization << '\n';
                }
}
} // namespace

int main(int argc, char** argv)
{
    try
    {
        if (argc < 3)
            throw std::invalid_argument(
                "запуск: practicum_run run|bench 1|2|3|all --case имя --out папка [--trace]");
        const std::string command = argv[1], target = argv[2];
        if (command != "run" && command != "bench")
            throw std::invalid_argument("неизвестная команда");
        std::string scenario = command == "run" ? "small" : "quick";
        fs::path out;
        bool trace = false;
        for (int i = 3; i < argc; ++i)
        {
            const std::string key = argv[i];
            if (key == "--trace")
                trace = true;
            else if ((key == "--case" || key == "--out") && i + 1 < argc)
            {
                const std::string value = argv[++i];
                if (key == "--case")
                    scenario = value;
                else
                    out = value;
            }
            else
                throw std::invalid_argument("неизвестный или неполный аргумент: " + key);
        }
        if (out.empty())
            throw std::invalid_argument("не задан каталог --out");
        fs::create_directories(out);
        std::cout << std::setprecision(7);
        for (int id = 1; id <= 3; ++id)
        {
            if (target != "all" && target != std::to_string(id))
                continue;
            const std::string module = id == 1 ? "poisson" : id == 2 ? "paths" : "network";
            fs::path path = fs::exists(scenario)
                                ? fs::path(scenario)
                                : fs::path("cases") / module / (scenario + ".case");
            Config c(path.string());
            const auto dir = out / module;
            fs::create_directories(dir);
            fs::copy_file(path, dir / "scenario.case", fs::copy_options::none);
            std::ofstream event_file;
            Observer observer;
            if (trace)
            {
                event_file = csv_file(dir / "events.csv");
                event_file << "scope,event,worker,item,time_s\n";
                // Поиск путей сериализует вызовы наблюдателя; остальные методы
                // вызывают его из управляющего потока.
                observer = [&](const Event& e)
                {
                    event_file << e.scope << ',' << e.name << ',' << e.worker << ',' << e.item
                               << ',' << e.time << '\n';
                };
            }
            std::cout << "лабораторная " << id << '\n';
            if (id == 1)
                poisson(c, dir, command == "bench", observer);
            else if (id == 2)
                paths(c, dir, command == "bench", observer);
            else
                network(c, dir, observer);
        }
        if (target != "all" && target != "1" && target != "2" && target != "3")
            throw std::invalid_argument("неверный номер лабораторной");
        std::cout << "результаты: " << out.string() << '\n';
    }
    catch (const std::exception& error)
    {
        std::cerr << "ошибка: " << error.what() << '\n';
        return 1;
    }
}
