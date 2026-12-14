#pragma once
#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

namespace series_lab {
using V = std::vector<double>;
// Signed return errors are always computed before observing the response.
// The seasonal equation is multiplicative SARIMA(1,1,0)x(1,0,0)[5]
// on log price. X variants use lagged peer log returns.
inline V forecast(const std::vector<V> &changes, std::size_t train, bool seasonal, bool external) {
    const auto &r = changes.front();
    if (train < 30 || train >= r.size() || (external && changes.size() != 3))
        return {};
    V coef(5, 0);
    auto predict = [&](std::size_t t) {
        double fitted = coef[0] + coef[1] * r[t - 1];
        if (seasonal)
            fitted += coef[2] * (r[t - 5] - coef[1] * r[t - 6]);
        if (external)
            fitted += coef[3] * changes[1][t - 1] + coef[4] * changes[2][t - 1];
        return fitted;
    };
    // Bounded coordinate least squares, conditional on the first six observations.
    bool converged = false;
    for (int pass = 0; pass < 800; ++pass) {
        double step = 0;
        for (int j = 0; j < 5; ++j) {
            if ((j == 2 && !seasonal) || (j >= 3 && !external))
                continue;
            double cross = 0, ss = 0;
            for (std::size_t t = 6; t < train; ++t) {
                const double dx = j == 0   ? 1
                                  : j == 1 ? r[t - 1] - coef[2] * r[t - 6]
                                  : j == 2 ? r[t - 5] - coef[1] * r[t - 6]
                                           : changes[j - 2][t - 1];
                cross += dx * (r[t] - predict(t));
                ss += dx * dx;
            }
            if (ss < 1e-20)
                return {};
            double next = coef[j] + cross / ss;
            if (j == 1 || j == 2)
                next = std::clamp(next, -.999, .999);
            step = std::max(step, std::abs(next - coef[j]));
            coef[j] = next;
        }
        if (step < 1e-7) {
            converged = true;
            break;
        }
    }
    if (!converged)
        return {};
    double mae = 0, ss = 0;
    for (std::size_t t = train; t < r.size(); ++t) {
        const double error = r[t] - predict(t);
        mae += std::abs(error);
        ss += error * error;
    }
    const double n = r.size() - train;
    return {mae / n, std::sqrt(ss / n), predict(r.size()), coef[1], coef[2]};
}
inline V kalman(const V &r, std::size_t train) {
    double level = 0, variance = 1, ss = 0, mae = 0;
    for (std::size_t i = 0; i < r.size(); ++i) {
        const double e = r[i] - level;
        if (i >= train) {
            mae += std::abs(e);
            ss += e * e;
        }
        variance += .01;
        const double gain = variance / (variance + 1);
        level += gain * e;
        variance *= 1 - gain;
    }
    const auto n = r.size() - train;
    return {mae / n, std::sqrt(ss / n), level};
}
inline double median(V v) {
    std::sort(v.begin(), v.end());
    return (v[(v.size() - 1) / 2] + v[v.size() / 2]) / 2;
}
inline V diagnostics(V r) {
    const auto med = median(r);
    V deviations = r;
    for (auto &v : deviations)
        v = std::abs(v - med);
    const double mad = median(deviations);
    const auto count = std::count_if(deviations.begin(), deviations.end(),
                                     [&](double v) { return v > 3.5 * 1.4826 * mad; });
    const double avg = std::accumulate(r.begin(), r.end(), 0.) / r.size();
    double positive = 0, negative = 0, zero = 0;
    for (auto &v : r) {
        if (v > 0)
            ++positive;
        else if (v < 0)
            ++negative;
        else
            ++zero;
        v -= avg;
    }
    double entropy = 0;
    for (auto n : {positive, negative, zero})
        if (n > 0) {
            const double p = n / r.size();
            entropy -= p * std::log2(p);
        }
    // Haar detail energy on non-overlapping pairs. Remove a lone endpoint.
    double high = 0, total = 0;
    for (std::size_t i = 1; i < r.size(); i += 2) {
        const double d = r[i] - r[i - 1];
        high += d * d * .5;
        total += r[i] * r[i] + r[i - 1] * r[i - 1];
    }
    // Bounded periodogram of at most 512 final returns with a Hann window.
    const auto n = std::min<std::size_t>(512, r.size());
    double power = 0, period = quant::unavailable();
    for (std::size_t k = 1; k <= n / 2; ++k) {
        double a = 0, b = 0;
        for (std::size_t i = 0; i < n; ++i) {
            const double angle = 6.283185307179586 * i;
            const double v = r[r.size() - n + i] * (.5 - .5 * std::cos(angle / (n - 1)));
            a += v * std::cos(angle * k / n);
            b += v * std::sin(angle * k / n);
        }
        if (a * a + b * b > power) {
            period = double(n) / k;
            power = a * a + b * b;
        }
    }
    return {mad, mad > 0 ? double(count) : quant::unavailable(), entropy,
            total > 0 ? high / total : quant::unavailable(), period};
}
} // namespace series_lab
