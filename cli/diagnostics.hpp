#pragma once
#include "quant/studies.hpp"
#include <algorithm>
#include <array>
#include <functional>
#include <cstdint>
#include <cmath>
#include <numeric>

namespace diagnostics {
using V = std::vector<double>;
using quant::unavailable;
inline double correlation(const V &x, const V &y) {
    const auto n = x.size();
    if (n < 2 || y.size() != n)
        return unavailable();
    const double a = std::accumulate(x.begin(), x.end(), 0.) / n;
    const double b = std::accumulate(y.begin(), y.end(), 0.) / n;
    double xx = 0, yy = 0, xy = 0;
    for (std::size_t i = 0; i < n; ++i) {
        xx += (x[i] - a) * (x[i] - a);
        yy += (y[i] - b) * (y[i] - b);
        xy += (x[i] - a) * (y[i] - b);
    }
    return xx > 0 && yy > 0 ? std::clamp(xy / std::sqrt(xx * yy), -1., 1.) : unavailable();
}
inline V ranks(const V &x) {
    V sorted = x, out;
    std::sort(sorted.begin(), sorted.end());
    for (double v : x) {
        const auto pair = std::equal_range(sorted.begin(), sorted.end(), v);
        out.push_back((pair.first - sorted.begin() + (pair.second - sorted.begin()) + 1) * .5);
    }
    return out;
}
// Pairwise rank dependence with ties, linear partial correlation and moving windows.
inline V dependence(const std::vector<std::array<double, 3>> &rows) {
    V x, y, z;
    for (const auto &r : rows) {
        x.push_back(r[0]);
        y.push_back(r[1]);
        z.push_back(r[2]);
    }
    double sum = 0, a = 0, b = 0;
    for (std::size_t i = 0; i < x.size(); ++i)
        for (std::size_t j = 0; j < i; ++j) {
            const int dx = (x[i] > x[j]) - (x[i] < x[j]);
            const int dy = (y[i] > y[j]) - (y[i] < y[j]);
            sum += dx * dy;
            a += dx * dx;
            b += dy * dy;
        }
    const double u = correlation(x, z), v = correlation(y, z);
    const double den = (1 - u * u) * (1 - v * v);
    V out{correlation(ranks(x), ranks(y)), a * b > 0 ? sum / std::sqrt(a * b) : unavailable(),
          den > 1e-14 ? (correlation(x, y) - u * v) / std::sqrt(den) : unavailable()};
    for (std::size_t i = 20; i <= x.size(); ++i)
        out.push_back(correlation(V(x.begin() + i - 20, x.begin() + i), V(y.begin() + i - 20, y.begin() + i)));
    return out;
}
// R/S slope over non-overlapping windows. Hill estimate uses a strictly positive loss tail.
inline V scaling(const V &r) {
    V x, y, losses;
    for (double v : r)
        if (v < 0)
            losses.push_back(-v);
    for (std::size_t width = 8; width * 4 <= r.size(); width *= 2) {
        double rs = 0;
        int used = 0;
        for (std::size_t j = 0; j + width <= r.size(); j += width) {
            const double mean = std::accumulate(r.begin() + j, r.begin() + j + width, 0.) / width;
            double sum = 0, low = 0, high = 0, ss = 0;
            for (std::size_t i = j; i < j + width; ++i) {
                const double d = r[i] - mean;
                sum += d;
                ss += d * d;
                low = std::min(low, sum);
                high = std::max(high, sum);
            }
            if (ss > 1e-22) {
                rs += (high - low) / std::sqrt(ss / width);
                ++used;
            }
        }
        if (used >= 4) {
            x.push_back(std::log(double(width)));
            y.push_back(std::log(rs / used));
        }
    }
    double h = unavailable(), hill = unavailable(), tail = unavailable();
    if (x.size() >= 3) {
        const double mx = std::accumulate(x.begin(), x.end(), 0.) / x.size();
        double xy = 0, xx = 0;
        for (std::size_t i = 0; i < x.size(); ++i) {
            xy += (x[i] - mx) * y[i];
            xx += (x[i] - mx) * (x[i] - mx);
        }
        h = xy / xx;
    }
    const auto k = r.size() / 20;
    if (k >= 10 && losses.size() > k) {
        std::sort(losses.begin(), losses.end(), std::greater<double>());
        const double threshold = losses[k];
        if (losses[k - 1] > threshold) {
            hill = 0;
            for (std::size_t i = 0; i < k; ++i)
                hill += std::log(losses[i] / threshold) / k;
            tail = threshold * std::pow(double(k) / (.01 * r.size()), hill);
        }
    }
    return {h, hill, tail, double(k)};
}
// Reproducible random starts and complete-trade permutations, training data only.
inline V resample(const std::vector<quant::Bar> &bars, const quant::SimConfig &cfg,
                  const quant::SimResult &run) {
    std::uint32_t seed = 42;
    auto next = [&](std::size_t bound) {
        seed = seed * 1664525u + 1013904223u;
        return seed % bound;
    };
    V starts, benchmark, trades, losses;
    for (int trial = 0; trial < 20; ++trial) {
        const auto offset = 1 + next(bars.size() / 2);
        starts.push_back(quant::backtest(bars, cfg, offset).metrics.total_return);
        benchmark.push_back(quant::buy_hold(bars, cfg, offset).metrics.total_return);
    }
    double prior = cfg.initial_cash;
    std::int64_t units = 0;
    for (const auto &e : run.journal) {
        if (e.quantity == 0)
            continue;
        units += e.quantity;
        if (!units) {
            trades.push_back(e.cash - prior);
            prior = e.cash;
        }
    }
    if (trades.size() >= 3) {
        for (int trial = 0; trial < 200; ++trial) {
            for (std::size_t n = trades.size(); n > 1; --n)
                std::swap(trades[n - 1], trades[next(n)]);
            double capital = cfg.initial_cash, peak = capital, worst = 0;
            for (double pnl : trades) {
                capital += pnl;
                peak = std::max(peak, capital);
                worst = std::max(worst, 1 - capital / peak);
            }
            losses.push_back(worst);
        }
    }
    std::sort(starts.begin(), starts.end());
    std::sort(benchmark.begin(), benchmark.end());
    std::sort(losses.begin(), losses.end());
    return {starts.front(), (starts[9] + starts[10]) * .5, starts.back(),
            (benchmark[9] + benchmark[10]) * .5, double(trades.size()),
            losses.empty() ? unavailable() : losses[189]};
}
} // namespace diagnostics
