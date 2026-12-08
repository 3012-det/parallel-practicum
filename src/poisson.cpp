#include "practicum/poisson.h"

#include <algorithm>
#include <cmath>
#include <omp.h>
#include <random>
#include <stdexcept>

namespace practicum
{
namespace
{
double atomic_read(const double& cell)
{
    double value;
#pragma omp atomic read relaxed
    value = cell;
    return value;
}
void atomic_write(double& cell, double value)
{
#pragma omp atomic write relaxed
    cell = value;
}
double solution(double x, double y, const std::string& problem)
{
    constexpr double pi = 3.14159265358979323846;
    if (problem == "sine")
        return std::sin(pi * x) * std::sin(pi * y);
    if (problem == "quadratic")
        return x * x + y * y;
    return 100 * (1 - 2 * x) * (1 - 2 * y);
}
double rhs(double x, double y, const std::string& problem)
{
    constexpr double pi = 3.14159265358979323846;
    if (problem == "sine")
        return -2 * pi * pi * solution(x, y, problem);
    return problem == "quadratic" ? 4 : 0;
}
} // namespace

PoissonResult solve_poisson(const PoissonOptions& o, const Observer& observe)
{
    if (o.n < 1 || o.n > 4096 || o.threads < 1 || o.threads > 256 || o.max_iterations < 1 ||
        !std::isfinite(o.tolerance) || o.tolerance <= 0 ||
        (o.method != "seq" && o.method != "async" && o.method != "block") ||
        (o.method == "block" && (o.block_size < 1 || o.block_size > 4096)) ||
        (o.stop != "change" && o.stop != "residual") ||
        (o.problem != "saddle" && o.problem != "sine" && o.problem != "quadratic"))
        throw std::invalid_argument("неверные параметры задачи Пуассона");
    const int width = o.n + 2;
    const double h = 1.0 / (o.n + 1), h2 = h * h;
    PoissonResult r;
    r.grid.resize(static_cast<std::size_t>(width) * width);
    std::vector<double> f(r.grid.size());
    auto at = [&](int i, int j) -> double&
    { return r.grid[static_cast<std::size_t>(i) * width + j]; };
    std::mt19937 random(o.seed);
    for (int i = 0; i < width; ++i)
        for (int j = 0; j < width; ++j)
        {
            const auto k = static_cast<std::size_t>(i) * width + j;
            f[k] = rhs(i * h, j * h, o.problem);
            at(i, j) = (i == 0 || j == 0 || i == width - 1 || j == width - 1)
                           ? solution(i * h, j * h, o.problem)
                           : (o.problem == "saddle" ? -100 + 200.0 * random() / 4294967295.0 : 0);
        }
    auto residual = [&]
    {
        double maximum = 0;
        for (int i = 1; i <= o.n; ++i)
            for (int j = 1; j <= o.n; ++j)
                maximum = std::max(maximum, std::abs((at(i - 1, j) + at(i + 1, j) + at(i, j - 1) +
                                                      at(i, j + 1) - 4 * at(i, j)) /
                                                         h2 -
                                                     f[static_cast<std::size_t>(i) * width + j]));
        return maximum;
    };
    omp_lock_t maximum_lock;
    omp_init_lock(&maximum_lock);
    const double start = wall_time();
    for (int iteration = 1; iteration <= o.max_iterations; ++iteration)
    {
        double maximum = 0;
        if (o.method == "seq")
        {
            for (int i = 1; i <= o.n; ++i)
                for (int j = 1; j <= o.n; ++j)
                {
                    const double old = at(i, j);
                    at(i, j) = 0.25 * (at(i - 1, j) + at(i + 1, j) + at(i, j - 1) + at(i, j + 1) -
                                       h2 * f[static_cast<std::size_t>(i) * width + j]);
                    maximum = std::max(maximum, std::abs(old - at(i, j)));
                }
        }
        else if (o.method == "block")
        {
            const int b = o.block_size;
            const int nb = (o.n + b - 1) / b;

            // Блоки одной диагональной волны независимы.
#pragma omp parallel num_threads(o.threads) reduction(max : maximum)
            {
                for (int wave = 0; wave < 2 * nb - 1; ++wave)
                {
                    const int first = std::max(0, wave - nb + 1);
                    const int last = std::min(nb - 1, wave);

#pragma omp for schedule(static)
                    for (int bi = first; bi <= last; ++bi)
                    {
                        const int bj = wave - bi;
                        const int i0 = bi * b + 1;
                        const int j0 = bj * b + 1;
                        const int i1 = std::min(o.n, i0 + b - 1);
                        const int j1 = std::min(o.n, j0 + b - 1);

                        for (int i = i0; i <= i1; ++i)
                            for (int j = j0; j <= j1; ++j)
                            {
                                const double old = at(i, j);
                                at(i, j) = 0.25 *
                                    (at(i - 1, j) + at(i + 1, j) +
                                     at(i, j - 1) + at(i, j + 1) -
                                     h2 * f[static_cast<std::size_t>(i) *
                                            width + j]);
                                maximum = std::max(
                                    maximum, std::abs(old - at(i, j)));
                            }
                    }
                    // Неявный барьер перед следующей волной.
                }
            }
        }
        else
        {
#pragma omp parallel for num_threads(o.threads) schedule(static)
            for (int i = 1; i <= o.n; ++i)
            {
                double row_max = 0;
                for (int j = 1; j <= o.n; ++j)
                {
                    const double old = atomic_read(at(i, j));
                    const double value =
                        0.25 * (atomic_read(at(i - 1, j)) + atomic_read(at(i + 1, j)) +
                                atomic_read(at(i, j - 1)) + atomic_read(at(i, j + 1)) -
                                h2 * f[static_cast<std::size_t>(i) * width + j]);
                    atomic_write(at(i, j), value);
                    row_max = std::max(row_max, std::abs(value - old));
                }
                omp_set_lock(&maximum_lock);
                maximum = std::max(maximum, row_max);
                omp_unset_lock(&maximum_lock);
            }
        }
        r.iterations = iteration;
        r.change = maximum;
        // Проверка невязки входит в измеряемое время всех версий.
        r.residual = residual();
        r.converged = (o.stop == "residual" ? r.residual : r.change) <= o.tolerance;
        if (r.converged)
            break;
    }
    r.seconds = wall_time() - start;
    omp_destroy_lock(&maximum_lock);
    for (int i = 1; i <= o.n; ++i)
        for (int j = 1; j <= o.n; ++j)
            r.error = std::max(r.error, std::abs(at(i, j) - solution(i * h, j * h, o.problem)));
    if (observe)
        observe({"poisson_done", -1, static_cast<std::size_t>(r.iterations), r.seconds});
    return r;
}
} // namespace practicum
