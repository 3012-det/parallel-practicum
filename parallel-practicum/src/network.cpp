#include "practicum/network.h"

#include <cmath>
#include <cstdint>
#include <numeric>
#include <queue>

namespace practicum
{
namespace
{
enum class Kind
{
    received,
    computed,
    taken,
    put,
    sent
};
enum class State
{
    idle,
    waiting_input,
    waiting_output,
    taking,
    computing,
    blocked,
    putting,
    finished
};
struct Packet
{
    int count;
    double work;
};
struct Worker
{
    State state = State::idle;
    int packet = -1;
    double since = 0;
};
struct Scheduled
{
    double time;
    std::size_t order;
    Kind kind;
    int worker, packet;
    bool operator>(const Scheduled& other) const
    {
        return time == other.time ? order > other.order : time > other.time;
    }
};
} // namespace

NetworkResult simulate_network(const NetworkOptions& o, const Observer& observe)
{
    if (o.records < 1 || o.records > 10000000 || o.workers < 1 || o.workers > 10000 ||
        o.batch < 1 || o.capacity < 1 || o.input_bytes < 1 || o.output_bytes < 1 ||
        (o.mode != "ideal" && o.mode != "blocking" && o.mode != "queued"))
        throw std::invalid_argument("неверные размеры модели сети");
    for (const double v : {o.latency_in, o.latency_out, o.take_cost, o.put_cost, o.jitter})
        if (!std::isfinite(v) || v < 0)
            throw std::invalid_argument("отрицательное или неконечное время");
    if (!std::isfinite(o.rate_in) || !std::isfinite(o.rate_out) || o.rate_in <= 0 ||
        o.rate_out <= 0 || !std::isfinite(o.compute_per_record) || o.compute_per_record <= 0 ||
        o.jitter >= 1)
        throw std::invalid_argument("неверная скорость или время обработки");

    const bool queued = o.mode == "queued", ideal = o.mode == "ideal";
    std::vector<Packet> packets;
    for (int first = 0; first < o.records;)
    {
        const int count = std::min(o.batch, o.records - first);
        double work = 0;
        for (int k = 0; k < count; ++k)
        {
            // Вес записи зависит от её номера, а не от разбиения на пакеты.
            const std::uint64_t hash =
                (static_cast<std::uint64_t>(first + k) + o.seed) * 2654435761ULL;
            work += o.compute_per_record * (1 + o.jitter * (2.0 * (hash % 1001) / 1000 - 1));
        }
        packets.push_back({count, work});
        first += count;
    }
    NetworkResult r;
    r.packets = static_cast<int>(packets.size());
    r.worker_useful.resize(o.workers);
    r.worker_input_wait.resize(o.workers);
    r.worker_output_wait.resize(o.workers);
    r.worker_queue.resize(o.workers);
    r.worker_tail.resize(o.workers);
    std::vector<bool> completed(packets.size(), false);
    std::vector<Worker> workers(o.workers);
    std::priority_queue<Scheduled, std::vector<Scheduled>, std::greater<Scheduled>> events;
    std::deque<int> incoming, outgoing, blocked;
    std::deque<std::pair<int, int>> requests, replies;
    std::size_t order = 0;
    int next = 0, reserved = 0, delivered = 0;
    bool channel_busy = false;
    double now = 0;
    auto state = [&](int w, State next_state)
    {
        const double elapsed = now - workers[w].since;
        switch (workers[w].state)
        {
        case State::idle:
        case State::waiting_input:
            r.worker_input_wait[w] += elapsed;
            break;
        case State::blocked:
        case State::waiting_output:
            r.worker_output_wait[w] += elapsed;
            break;
        case State::taking:
        case State::putting:
            r.worker_queue[w] += elapsed;
            break;
        case State::finished:
            r.worker_tail[w] += elapsed;
            break;
        case State::computing:
            break;
        }
        workers[w].state = next_state;
        workers[w].since = now;
    };
    auto emit = [&](const char* name, int w, int packet)
    {
        if (observe)
            observe({name, w, static_cast<std::size_t>(packet), now});
    };
    auto schedule = [&](double delay, Kind kind, int w, int packet)
    { events.push({now + delay, order++, kind, w, packet}); };
    auto request = [&](int w)
    {
        if (next < r.packets)
        {
            state(w, State::waiting_input);
            requests.push_back({w, next++});
        }
        else
            state(w, State::finished);
    };
    auto compute = [&](int w, int packet)
    {
        state(w, State::computing);
        workers[w].packet = packet;
        emit("compute_started", w, packet);
        schedule(packets[packet].work, Kind::computed, w, packet);
    };
    auto transfer = [&](bool send, int w, int packet)
    {
        channel_busy = true;
        const double duration =
            ideal ? 0
                  : (send ? o.latency_out + static_cast<double>(packets[packet].count) *
                                                o.output_bytes / o.rate_out
                          : o.latency_in + static_cast<double>(packets[packet].count) *
                                               o.input_bytes / o.rate_in);
        r.channel_seconds += duration;
        emit(send ? "send_started" : "receive_started", w, packet);
        schedule(duration, send ? Kind::sent : Kind::received, w, packet);
    };
    // Каждый вызов лишь начинает доступные стадии. Их завершения — отдельные события.
    auto pump = [&]
    {
        if (queued)
        {
            while (!blocked.empty() && static_cast<int>(outgoing.size()) + reserved < o.capacity)
            {
                const int w = blocked.front();
                blocked.pop_front();
                ++reserved;
                state(w, State::putting);
                r.queue_seconds += o.put_cost;
                r.output_peak =
                    std::max(r.output_peak, static_cast<int>(outgoing.size()) + reserved);
                schedule(o.put_cost, Kind::put, w, workers[w].packet);
            }
            for (int w = 0; w < o.workers && !incoming.empty(); ++w)
                if (workers[w].state == State::idle)
                {
                    const int packet = incoming.front();
                    incoming.pop_front();
                    state(w, State::taking);
                    workers[w].packet = packet;
                    r.queue_seconds += o.take_cost;
                    schedule(o.take_cost, Kind::taken, w, packet);
                }
            if (delivered == r.packets && incoming.empty())
                for (int w = 0; w < o.workers; ++w)
                    if (workers[w].state == State::idle)
                        state(w, State::finished);
        }
        if (channel_busy)
            return;
        if (queued)
        {
            if (!outgoing.empty())
            {
                const int packet = outgoing.front();
                outgoing.pop_front();
                transfer(true, -1, packet);
            }
            else if (next < r.packets && static_cast<int>(incoming.size()) < o.capacity)
                transfer(false, -1, next++);
        }
        else if (!replies.empty())
        {
            const auto [w, packet] = replies.front();
            replies.pop_front();
            transfer(true, w, packet);
        }
        else if (!requests.empty())
        {
            const auto [w, packet] = requests.front();
            requests.pop_front();
            transfer(false, w, packet);
        }
    };
    if (!queued)
        for (int w = 0; w < o.workers; ++w)
            request(w);
    pump();
    while (!events.empty())
    {
        const auto event = events.top();
        events.pop();
        now = event.time;
        const int w = event.worker, packet = event.packet;
        switch (event.kind)
        {
        case Kind::received:
            channel_busy = false;
            ++delivered;
            emit("receive_done", w, packet);
            if (queued)
            {
                incoming.push_back(packet);
                r.input_peak = std::max(r.input_peak, static_cast<int>(incoming.size()));
            }
            else
                compute(w, packet);
            break;
        case Kind::taken:
            compute(w, packet);
            break;
        case Kind::computed:
            r.worker_useful[w] += packets[packet].work;
            emit("compute_done", w, packet);
            if (queued)
            {
                state(w, State::blocked);
                blocked.push_back(w);
            }
            else
            {
                state(w, State::waiting_output);
                replies.push_back({w, packet});
            }
            break;
        case Kind::put:
            --reserved;
            outgoing.push_back(packet);
            state(w, State::idle);
            emit("queue_put_done", w, packet);
            break;
        case Kind::sent:
            channel_busy = false;
            if (completed[packet])
                throw std::logic_error("результат получен повторно");
            completed[packet] = true;
            r.completed += packets[packet].count;
            emit("send_done", w, packet);
            if (!queued)
                request(w);
            break;
        }
        pump();
        // Отправка освободила место; можно запустить ожидающий put без новой передачи.
        if (queued && !blocked.empty() && static_cast<int>(outgoing.size()) + reserved < o.capacity)
            pump();
    }
    if (r.completed != o.records ||
        !std::all_of(completed.begin(), completed.end(), [](bool v) { return v; }))
        throw std::logic_error("модель остановилась с необработанными записями");
    r.model_seconds = now;
    for (int w = 0; w < o.workers; ++w)
        state(w, workers[w].state);
    r.useful_seconds = std::accumulate(r.worker_useful.begin(), r.worker_useful.end(), 0.0);
    r.utilization = r.useful_seconds / (o.workers * r.model_seconds);
    r.idle_fraction = 1 - r.utilization;
    return r;
}
} // namespace practicum
