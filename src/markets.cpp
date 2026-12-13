#include "quant/studies.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>
#include <tuple>
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#endif
namespace quant::study {
namespace {
double dot(const Series &a, const Series &b) {
    return std::inner_product(a.begin(), a.end(), b.begin(), 0.);
}
double average(const Series &a) {
    return std::accumulate(a.begin(), a.end(), 0.) / a.size();
}
// Use contiguous slices for rolling windows, without temporary series. SSE2 is a baseline on x64.
double covariance_window(const double *a, const double *b, std::size_t count) {
    const double x = std::accumulate(a, a + count, 0.) / count;
    const double y = std::accumulate(b, b + count, 0.) / count;
    double cross = 0;
    std::size_t i = 0;
#if (defined(__SSE2__) || defined(_M_X64)) && !defined(QUANT_SCALAR)
    if (count >= 16) {
        auto total = _mm_setzero_pd();
        const auto ax = _mm_set1_pd(x), by = _mm_set1_pd(y);
        for (; i + 1 < count; i += 2) {
            const auto dx = _mm_sub_pd(_mm_loadu_pd(a + i), ax);
            const auto dy = _mm_sub_pd(_mm_loadu_pd(b + i), by);
            total = _mm_add_pd(total, _mm_mul_pd(dx, dy));
        }
        double parts[2];
        _mm_storeu_pd(parts, total);
        cross = parts[0] + parts[1];
    }
#endif
    for (; i < count; ++i)
        cross += (a[i] - x) * (b[i] - y);
    return cross / (count - 1);
}
double covariance(const Series &a, const Series &b) {
    return covariance_window(a.data(), b.data(), a.size());
}
Allocation allocation(const Matrix &cov, const Series &means, const Series &weights) {
    double variance = 0;
    for (std::size_t i = 0; i < weights.size(); ++i)
        variance += weights[i] * dot(cov[i], weights);
    return {weights, dot(weights, means), std::sqrt(std::max(0., variance))};
}
// Enumerating the long-only active sets costs at most 63 systems for six assets.
Series solve(Matrix matrix, Series rhs) {
    for (std::size_t j = 0; j < rhs.size(); ++j) {
        const double pivot = matrix[j][j];
        if (!(pivot > 0))
            return {};
        for (auto &x : matrix[j])
            x /= pivot;
        rhs[j] /= pivot;
        for (std::size_t k = 0; k < rhs.size(); ++k)
            if (k != j) {
                const double f = matrix[k][j];
                for (std::size_t i = j; i < rhs.size(); ++i)
                    matrix[k][i] -= f * matrix[j][i];
                rhs[k] -= f * rhs[j];
            }
    }
    return rhs;
}
Allocation minimum(const Matrix &cov, const Series &means, std::optional<double> target) {
    Allocation best;
    const int n = static_cast<int>(means.size());
    for (int mask = 1; mask < (1 << n); ++mask) {
        std::vector<int> indices;
        for (int i = 0; i < n; ++i)
            if (mask & (1 << i))
                indices.push_back(i);
        Series m;
        Matrix sub;
        for (int i : indices) {
            m.push_back(means[i]);
            sub.emplace_back();
            for (int j : indices)
                sub.back().push_back(cov[i][j]);
        }
        auto unit = solve(sub, Series(m.size(), 1)), premium = solve(sub, m);
        if (unit.empty() || premium.empty())
            continue;
        const double a = std::accumulate(unit.begin(), unit.end(), 0.), b = dot(unit, m),
                     d = a * dot(premium, m) - b * b;
        double x = 1 / a, y = 0;
        if (target && std::abs(*target - b / a) > 1e-12) {
            if (d <= 1e-15)
                continue;
            x = (dot(premium, m) - b * (*target)) / d;
            y = (a * (*target) - b) / d;
        }
        Series weights(n, 0);
        bool valid = true;
        for (std::size_t k = 0; k < m.size(); ++k) {
            const double value = x * unit[k] + y * premium[k];
            if (value < -1e-8 || !std::isfinite(value))
                valid = false;
            weights[indices[k]] = std::max(0., value);
        }
        double sum = std::accumulate(weights.begin(), weights.end(), 0.);
        if (!valid || std::abs(sum - 1) > 1e-6)
            continue;
        for (auto &v : weights)
            v /= sum;
        const auto candidate = allocation(cov, means, weights);
        if (target && std::abs(candidate.mean - *target) > 1e-8)
            continue;
        if (best.weights.empty() || candidate.sigma < best.sigma)
            best = candidate;
    }
    return best;
}
void allocations(const Matrix &returns, Markets &out) {
    Series means;
    Matrix cov;
    for (const auto &a : returns) {
        means.push_back(average(a));
        cov.emplace_back();
        for (const auto &b : returns)
            cov.back().push_back(covariance(a, b));
    }
    double largest = 0;
    for (std::size_t i = 0; i < cov.size(); ++i) {
        if (cov[i][i] <= 1e-18)
            return;
        largest = std::max(largest, cov[i][i]);
    }
    for (std::size_t i = 0; i < cov.size(); ++i)
        cov[i][i] += largest * 1e-8;
    auto start = minimum(cov, means, std::nullopt);
    if (start.weights.empty())
        return;
    out.frontier.push_back(start);
    const double highest = *std::max_element(means.begin(), means.end());
    if (highest - start.mean > 1e-12)
        for (int i = 1; i <= 12; ++i) {
            auto p = minimum(cov, means, start.mean + (highest - start.mean) * i / 12);
            if (!p.weights.empty())
                out.frontier.push_back(p);
        }
    // Coordinate descent for x_i (Sigma*x)_i = 1, then normalize all weights.
    Series w(cov.size(), 1);
    for (int pass = 0; pass < 1000; ++pass) {
        for (std::size_t i = 0; i < w.size(); ++i) {
            const double a = cov[i][i], b = dot(cov[i], w) - a * w[i];
            const auto root = std::sqrt(b * b + 4 * a);
            w[i] = b > 0 ? 2 / (b + root) : (root - b) / (2 * a);
        }
        double error = 0;
        for (std::size_t i = 0; i < w.size(); ++i)
            error = std::max(error, std::abs(w[i] * dot(cov[i], w) - 1));
        if (error < 1e-6) {
            double sum = std::accumulate(w.begin(), w.end(), 0.);
            for (auto &x : w)
                x /= sum;
            out.parity = allocation(cov, means, w);
            break;
        }
    }
}
void pairs(const Universe &paired, double cost, Markets &out) {
    const auto n = paired.front().size(), train = n * 3 / 5;
    if (train < 30)
        return;
    Series x, y;
    for (std::size_t i = 0; i < train; ++i) {
        x.push_back(std::log(paired[1][i].close));
        y.push_back(std::log(paired[0][i].close));
    }
    const auto variance = covariance(x, x);
    if (variance < 1e-18)
        return;
    out.hedge = covariance(x, y) / variance;
    const double intercept = average(y) - out.hedge * average(x);
    for (std::size_t i = 0; i < n; ++i)
        out.spread.push_back(std::log(paired[0][i].close) - intercept -
                             out.hedge * std::log(paired[1][i].close));
    const auto &e = out.spread;
    double xx = 0, xy = 0, sse = 0;
    for (std::size_t i = 1; i < train; ++i) {
        xx += e[i - 1] * e[i - 1];
        xy += e[i - 1] * (e[i] - e[i - 1]);
    }
    if (xx < 1e-16)
        return;
    const double slope = xy / xx;
    for (std::size_t i = 1; i < train; ++i)
        sse += std::pow(e[i] - e[i - 1] - slope * e[i - 1], 2);
    // MacKinnon 2010, two variables, constant in first stage. Residual ADF with zero lags.
    const double m = train - 1;
    out.critical = -3.33613 - 6.1101 / m - 6.823 / (m * m);
    if (sse > 1e-20)
        out.eg = slope * std::sqrt(xx * (m - 1) / sse);
    const double sd = std::sqrt((xx + e[train - 1] * e[train - 1]) / m);
    for (auto &value : out.spread)
        value /= sd;
    if (out.hedge <= 0)
        return;
    // Self-financing hypothetical two-leg spread, one unit of starting equity, fixed sizes until exit.
    int side = 0;
    double cash = 1, left = 0, right = 0;
    auto trade = [&](int next, double a, double b) {
        const double equity = cash + left * a + right * b;
        const double u = next * std::max(0., equity) / (1 + out.hedge);
        const double dl = u / a - left, dr = -out.hedge * u / b - right;
        cash -= dl * a + dr * b + cost * (std::abs(dl) * a + std::abs(dr) * b);
        left += dl;
        right += dr;
        side = next;
        ++out.pair_fills;
    };
    for (std::size_t i = train; i < n; ++i) {
        const auto &a = paired[0][i], &b = paired[1][i];
        const double z = out.spread[i - 1];
        if (side && side * z >= 0)
            trade(0, a.open, b.open);
        else if (!side && std::abs(z) >= 2 && cash > 0)
            trade(z > 0 ? -1 : 1, a.open, b.open);
        if (side && i + 1 == n)
            trade(0, a.close, b.close);
        out.pair_equity.push_back(cash + left * a.close + right * b.close);
    }
}
} // namespace
Markets markets(const Universe &assets, int window, double cost, const std::atomic<bool> *cancel,
                std::size_t peer) {
    if (peer == 0 || peer >= assets.size() || assets.size() < 2 || assets.size() > 6 || window < 3 ||
        window > 500 || !std::isfinite(cost) || cost < 0 || cost > .2)
        throw std::invalid_argument("Invalid aligned market request");
    using Key = std::tuple<std::int64_t, std::int64_t, std::int64_t, std::int64_t>;
    std::vector<std::map<Key, std::size_t>> indices(assets.size());
    for (std::size_t k = 0; k < assets.size(); ++k) {
        const auto &bars = assets[k];
        validate_bars(bars);
        for (std::size_t i = 1; i < bars.size(); ++i)
            indices[k].emplace(Key{bars[i - 1].time, bars[i - 1].end, bars[i].time, bars[i].end}, i);
    }
    Matrix returns(assets.size());
    Universe paired(2);
    Matrix matched(2);
    for (const auto &item : indices.front()) {
        if (cancel && cancel->load())
            throw std::runtime_error("Cancelled");
        const auto &key = item.first;
        if (indices[peer].count(key)) {
            for (std::size_t k = 0; k < 2; ++k) {
                const auto j = k ? peer : 0;
                const auto i = indices[j].at(key);
                paired[k].push_back(assets[j][i]);
                matched[k].push_back(assets[j][i].close / assets[j][i - 1].close - 1);
            }
        }
        if (!std::all_of(indices.begin(), indices.end(), [&](const auto &index) { return index.count(key); }))
            continue;
        for (std::size_t k = 0; k < assets.size(); ++k) {
            const auto i = indices[k].at(key);
            const auto &bars = assets[k];
            returns[k].push_back(bars[i].close / bars[i - 1].close - 1);
        }
    }
    Markets out;
    out.observations = returns[0].size();
    if (out.observations >= 3)
        allocations(returns, out);
    out.pair_observations = matched[0].size();
    if (out.pair_observations < 3)
        return out;
    const auto &a = matched[0];
    const auto &b = matched[1];
    if (covariance(b, b) > 1e-18) {
        out.beta = covariance(a, b) / covariance(b, b);
        out.alpha = average(a) - out.beta * average(b);
    }
    for (std::size_t i = window; i <= a.size(); ++i) {
        const auto *first = a.data() + i - window;
        const auto *second = b.data() + i - window;
        const double denom =
            std::sqrt(covariance_window(first, first, window) * covariance_window(second, second, window));
        out.rolling.push_back(denom > 0
                                  ? std::clamp(covariance_window(first, second, window) / denom, -1., 1.)
                                  : unavailable());
    }
    pairs(paired, cost, out);
    return out;
}
Series total_return_index(const History &bars, const std::vector<Action> &events) {
    validate_bars(bars);
    if (events.size() >= bars.size())
        throw std::invalid_argument("Too many actions");
    Series index{100};
    std::size_t j = 0;
    for (std::size_t i = 1; i < bars.size(); ++i) {
        double ratio = 1, dividend = 0;
        if (j < events.size() && events[j].effective == bars[i].time) {
            const auto &event = events[j++];
            ratio = event.shares_per_old_share;
            dividend = event.cash_per_old_share;
            if (event.known > event.effective || event.known <= 0 || !std::isfinite(dividend) ||
                dividend < 0 || !std::isfinite(ratio) || ratio <= 0)
                throw std::invalid_argument("Invalid or late corporate action");
        }
        const double value = index.back() * (bars[i].close * ratio + dividend) / bars[i - 1].close;
        if (!std::isfinite(value) || value <= 0)
            throw std::overflow_error("Invalid index");
        index.push_back(value);
    }
    if (j != events.size())
        throw std::invalid_argument("Unknown or duplicate event date");
    return index;
}
} // namespace quant::study
