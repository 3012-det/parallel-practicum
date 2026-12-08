#pragma once
#include "practicum/common.h"

namespace practicum
{
struct PoissonOptions
{
    int n = 32, threads = 1, max_iterations = 200000;
    double tolerance = 1e-4;
    std::string method = "seq", problem = "saddle", stop = "residual";
    unsigned seed = 2026;
    int block_size = 16;
};
struct PoissonResult
{
    int iterations = 0;
    double seconds = 0, change = 0, error = 0, residual = 0;
    bool converged = false;
    std::vector<double> grid;
};

// seq — 6.1; async — 6.3; block — блочно-волновой 6.6.
PoissonResult solve_poisson(const PoissonOptions& options, const Observer& observe = {});
} // namespace practicum
