#pragma once
#include "practicum/common.h"

#include <cstdint>
#include <limits>

namespace practicum
{
constexpr std::int64_t infinity = std::numeric_limits<std::int64_t>::max() / 4;
struct Edge
{
    int from, to;
    std::int64_t weight;
};
struct Graph
{
    int vertices;
    std::vector<Edge> edges;
};
struct SourcePaths
{
    int source;
    std::vector<std::int64_t> distance;
    std::vector<int> previous;
};
struct PathsOptions
{
    int threads = 4;
    std::size_t queue_capacity = 4;
    std::string output_mode = "async";
};
struct PathsResult
{
    double seconds = 0, compute_finished = 0, first_write = -1, source_seconds = 0;
    std::size_t records = 0, queue_peak = 0;
    bool overlapped = false;
};
Graph read_graph(const std::string& path);
Graph generate_graph(int vertices, int edges, unsigned seed, bool negative = false);
std::vector<int> restore_path(const SourcePaths& paths, int target);
std::vector<SourcePaths> johnson_reference(const Graph& graph);
PathsResult stream_paths(const Graph& graph, const PathsOptions& options,
                         const std::string& filename, const Observer& observe = {});
} // namespace practicum
