#pragma once
#include "practicum/common.h"

namespace practicum
{
struct NetworkOptions
{
    int records = 2048, workers = 4, batch = 16, capacity = 4;
    int input_bytes = 64, output_bytes = 16;
    double latency_in = 0.002, latency_out = 0.002;
    double rate_in = 2000000, rate_out = 2000000;
    double compute_per_record = 0.0002, take_cost = 0.00001, put_cost = 0.00001;
    double jitter = 0;
    unsigned seed = 2026;
    std::string mode = "queued";
};
struct NetworkResult
{
    double model_seconds = 0, useful_seconds = 0, channel_seconds = 0, queue_seconds = 0;
    double utilization = 0, idle_fraction = 0;
    int completed = 0, packets = 0, input_peak = 0, output_peak = 0;
    std::vector<double> worker_useful;
    std::vector<double> worker_input_wait, worker_output_wait, worker_queue, worker_tail;
};

// Один общий полудуплексный канал; времена задаются в секундах и байтах/с.
NetworkResult simulate_network(const NetworkOptions& options, const Observer& observe = {});
} // namespace practicum
