#include "quant/studies.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>
#include <stdexcept>

namespace quant::study {
namespace {
double mean(const Series &data) {
    return std::accumulate(data.begin(), data.end(), 0.0) / data.size();
}
double square(double x) {
    return x * x;
}
void check(const std::atomic<bool> *cancel) {
    if (cancel && cancel->load())
        throw std::runtime_error("Cancelled");
}
// Solve the small, scaled normal equations for the auxiliary ARCH regression.
double arch_statistic(Series residuals, int lags) {
    const auto n = residuals.size() - lags;
    for (auto &x : residuals)
        x *= x;
    const double scale = mean(residuals);
    if (scale <= 0)
        return unavailable();
    for (auto &x : residuals)
        x /= scale;
    Matrix gram(lags + 1, Series(lags + 2));
    double yy = 0, sum = 0;
    for (std::size_t i = lags; i < residuals.size(); ++i) {
        yy += square(residuals[i]);
        sum += residuals[i];
        for (int j = 0; j <= lags; ++j) {
            const double v = j ? residuals[i - j] : 1;
            for (int k = 0; k <= lags; ++k)
                gram[j][k] += v * (k ? residuals[i - k] : 1);
            gram[j].back() += v * residuals[i];
        }
    }
    auto original = gram;
    for (int j = 0; j <= lags; ++j) {
        const double diagonal = gram[j][j];
        if (diagonal < 1e-10)
            return unavailable();
        for (auto &x : gram[j])
            x /= diagonal;
        for (int k = 0; k <= lags; ++k)
            if (k != j) {
                const auto factor = gram[k][j];
                for (int h = j; h <= lags + 1; ++h)
                    gram[k][h] -= factor * gram[j][h];
            }
    }
    const double centered = yy - sum * sum / n;
    if (centered <= 1e-10)
        return unavailable();
    for (int j = 0; j <= lags; ++j)
        yy -= original[j].back() * gram[j].back();
    return n * std::clamp(1 - yy / centered, 0., 1.);
}
struct Arma {
    double drift = 0, ar1 = 0, ar2 = 0, ma = 0;
    double predict(const Series &delta, std::size_t i, double previous) const {
        return drift + ar1 * delta[i - 1] + ar2 * delta[i - 2] + ma * previous;
    }
};
// Bounded coordinate search, conditional Gaussian likelihood. All candidates share burn-in.
template <class Objective>
Series optimize(Series initial, Series steps, Objective objective, const std::atomic<bool> *cancel) {
    double best = objective(initial);
    for (int iteration = 0; iteration < 60; ++iteration) {
        check(cancel);
        bool improved = false;
        for (std::size_t j = 0; j < initial.size(); ++j) {
            if (!steps[j])
                continue;
            for (int sign : {-1, 1}) {
                auto candidate = initial;
                candidate[j] += sign * steps[j];
                double value = objective(candidate);
                if (std::isfinite(value) && value < best) {
                    initial = candidate;
                    improved = true;
                    best = value;
                }
            }
        }
        if (!improved)
            for (auto &s : steps)
                s *= .5;
        if (*std::max_element(steps.begin(), steps.end()) < 1e-6)
            break;
    }
    return initial;
}
Prediction fit_order(const History &bars, const Series &delta, std::size_t train, int p, int q,
                     const std::atomic<bool> *cancel) {
    auto loss = [&](const Series &params) {
        const auto a = params[1], b = params[2], theta = params[3];
        if (std::abs(b) >= .999 || std::abs(theta) >= .999 || a + b >= .999 || b - a >= .999)
            return 1e100;
        Arma model{params[0], a, b, theta};
        double previous = 0, sse = 0;
        for (std::size_t i = 2; i < train - 1; ++i) {
            previous = delta[i] - model.predict(delta, i, previous);
            sse += square(previous);
        }
        return sse;
    };
    double scale = 0;
    for (std::size_t i = 0; i < train - 1; ++i)
        scale += std::abs(delta[i]);
    scale /= train - 1;
    const auto params =
        optimize({0, 0, 0, 0}, {scale * .25, p ? .2 : 0, p == 2 ? .2 : 0, q ? .2 : 0}, loss, cancel);
    Arma model{params[0], params[1], params[2], params[3]};
    Prediction result;
    result.p = p;
    result.q = q;
    const auto n = train - 3;
    const double log_cost =
        n * (std::log(std::max(1e-30, loss(params) / n)) + 1 + std::log(2 * std::acos(-1.)));
    result.aic = log_cost + 2 * (p + q + 2);
    result.bic = log_cost + std::log(double(n)) * (p + q + 2);
    Series residuals;
    double previous = 0;
    for (std::size_t i = 2; i < delta.size(); ++i) {
        const double pred = model.predict(delta, i, previous);
        previous = delta[i] - pred;
        if (i < train - 1)
            residuals.push_back(previous);
        else {
            result.predictions.push_back(bars[i].close + pred);
            result.mae += std::abs(previous);
            result.rmse += square(previous);
        }
    }
    result.next = bars.back().close + model.predict(delta, delta.size(), previous);
    result.mae /= result.predictions.size();
    result.rmse = std::sqrt(result.rmse / result.predictions.size());
    if (scale > 0)
        result.mase = result.mae / scale;
    result.residuals = diagnostics(residuals);
    return result;
}
Volatility fit_volatility(const Series &data, int kind, const std::atomic<bool> *cancel) {
    const double mu = mean(data);
    Series residuals;
    double variance = 0;
    for (double r : data) {
        residuals.push_back((r - mu) * 100);
        variance += square(residuals.back()) / data.size();
    }
    Volatility fit;
    fit.model = kind == 0 ? "GARCH" : kind == 1 ? "EGARCH" : "GJR-GARCH";
    if (variance < 1e-14)
        return fit;
    // Fit in percentage units. h[t] depends only on data through t-1.
    auto loss = [&](const Series &par, Series *path = nullptr) {
        const double w = par[0], a = par[1], b = par[2], g = par[3];
        if (std::abs(b) >= .999 || a < 0 || a > 2 || std::abs(g) > 2 ||
            (kind != 1 && (w <= 0 || b < 0 || a + g < 0 || a + b + .5 * g >= .999)))
            return 1e100;
        double h = variance, value = 0;
        for (double e : residuals) {
            if (path)
                path->push_back(std::sqrt(h) * .01);
            value += .5 * (std::log(h) + square(e) / h + std::log(2 * std::acos(-1.)));
            if (kind == 1) {
                const double z = e / std::sqrt(h);
                h = std::exp(w + b * std::log(h) + a * (std::abs(z) - std::sqrt(2 / std::acos(-1.))) + g * z);
            } else
                h = w + b * h + (a + (e < 0 ? g : 0)) * square(e);
            if (!(h > 1e-20 && h < 1e20))
                return 1e100;
        }
        if (path)
            fit.next = std::sqrt(h) * .01;
        return value;
    };
    const bool log_model = kind == 1;
    const auto params = optimize({log_model ? .1 * std::log(variance) : .1 * variance, .1, .8, 0},
                                 {log_model ? .1 : .05 * variance, .05, .05, kind ? .05 : 0}, loss, cancel);
    fit.omega = params[0];
    fit.alpha = params[1];
    fit.beta = params[2];
    fit.gamma = params[3];
    fit.log_likelihood = -loss(params, &fit.sigma);
    if (fit.log_likelihood <= -1e99) {
        fit.log_likelihood = unavailable();
        fit.sigma.clear();
    }
    return fit;
}
} // namespace
Series dynamic_correlation(const Series &left, const Series &right, const std::atomic<bool> *cancel) {
    if (left.size() != right.size() || left.size() < 50 || left.size() > 5000)
        throw std::invalid_argument("DCC requires 50..5000 aligned returns");
    for (const auto *r : {&left, &right})
        for (double x : *r)
            if (!std::isfinite(x) || std::abs(x) > 100)
                throw std::invalid_argument("Invalid log return");
    const auto n = left.size();
    const auto l = fit_volatility(left, 0, cancel), r = fit_volatility(right, 0, cancel);
    if (l.sigma.size() != n || r.sigma.size() != n)
        return {};
    const auto ml = mean(left), mr = mean(right);
    Series a(n), b(n), c(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double x = (left[i] - ml) / l.sigma[i], y = (right[i] - mr) / r.sigma[i];
        a[i] = x * x;
        b[i] = y * y;
        c[i] = x * y;
    }
    const double aa = mean(a), bb = mean(b), cc = mean(c);
    if (aa * bb - cc * cc <= 1e-10)
        return {};
    double best = INFINITY;
    Series result;
    for (int ia = 0; ia <= 19; ++ia) {
        check(cancel);
        for (int ib = 0; ib + ia <= 19; ++ib) {
            const double alpha = ia * .05, beta = ib * .05, weight = 1 - alpha - beta;
            double u = aa, v = bb, w = cc, loss = 0;
            for (std::size_t i = 0; i < n; ++i) {
                const double rho = w / std::sqrt(u * v), d = 1 - rho * rho;
                if (!(d > 1e-12)) {
                    loss = INFINITY;
                    break;
                }
                loss += std::log(d) + (a[i] + b[i] - 2 * rho * c[i]) / d;
                u = weight * aa + alpha * a[i] + beta * u;
                v = weight * bb + alpha * b[i] + beta * v;
                w = weight * cc + alpha * c[i] + beta * w;
            }
            if (loss < best) {
                best = loss;
                result = {alpha, beta, w / std::sqrt(u * v)};
            }
        }
    }
    return result;
}

Diagnostics diagnostics(const Series &residuals) {
    if (residuals.size() < 12 || residuals.size() > 5000)
        throw std::invalid_argument("Invalid sample length");
    Diagnostics out;
    const auto n = residuals.size();
    const auto center = mean(residuals);
    double m2 = 0, m3 = 0, m4 = 0;
    for (auto x : residuals) {
        if (!std::isfinite(x) || std::abs(x) > 1e20)
            throw std::invalid_argument("Invalid residual");
        x -= center;
        m2 += square(x) / n;
        m3 += square(x) * x / n;
        m4 += square(square(x)) / n;
    }
    if (m2 <= 1e-24)
        return out;
    out.jarque_bera = n * (square(m3) / std::pow(m2, 3) + .25 * square(m4 / square(m2) - 3)) / 6;
    const auto rho = acf(residuals, out.lags);
    out.ljung_box = 0;
    for (int k = 1; k <= out.lags; ++k)
        out.ljung_box += n * (n + 2) * square(rho.at(k)) / (n - k);
    out.arch_lm = arch_statistic(residuals, out.lags);
    return out;
}
Forecast forecast(const History &bars, bool bic, unsigned seed, const std::atomic<bool> *cancel) {
    validate_bars(bars);
    if (bars.size() < 50)
        throw std::invalid_argument("Need 50 observations");
    Forecast out;
    out.training = bars.size() * 4 / 5;
    Series delta, returns;
    for (std::size_t i = 1; i < bars.size(); ++i) {
        delta.push_back(bars[i].close - bars[i - 1].close);
        returns.push_back(std::log(bars[i].close / bars[i - 1].close));
    }
    for (int p = 0; p <= 2; ++p)
        for (int q = 0; q <= 1; ++q)
            out.candidates.push_back(fit_order(bars, delta, out.training, p, q, cancel));
    std::stable_sort(out.candidates.begin(), out.candidates.end(),
                     [bic](const auto &a, const auto &b) { return bic ? a.bic < b.bic : a.aic < b.aic; });
    for (int model = 0; model < 3; ++model)
        out.volatility.push_back(fit_volatility(returns, model, cancel));
    const double mu = mean(returns);
    double sum = 0, ss = 0, peak = 0;
    for (std::size_t i = 0; i < returns.size(); ++i) {
        sum += returns[i] - mu;
        ss += square(returns[i] - mu);
        if (std::abs(sum) > peak) {
            peak = std::abs(sum);
            out.change_point = i + 1;
        }
    }
    if (ss > 1e-24)
        out.cusum = peak / std::sqrt(ss);
    std::sort(returns.begin(), returns.end());
    const auto worst = (returns.size() + 19) / 20;
    out.var95 = -std::expm1(returns[worst - 1]);
    for (std::size_t i = 0; i < worst; ++i)
        out.es95 -= std::expm1(returns[i]) / worst;
    std::mt19937 rng(seed);
    std::normal_distribution<double> normal;
    const double sigma = std::sqrt(ss / (returns.size() - 1));
    Series paths(1000, 0);
    for (int t = 1; t <= 30; ++t) {
        check(cancel);
        for (auto &x : paths)
            x += mu + sigma * normal(rng);
        auto sorted = paths;
        std::sort(sorted.begin(), sorted.end());
        auto point = [&](int i) {
            double value = bars.back().close * std::exp(sorted[i]);
            if (!std::isfinite(value) || value <= 0)
                throw std::overflow_error("Simulation overflow");
            return value;
        };
        out.p05.push_back(point(49));
        out.median.push_back(point(499));
        out.p95.push_back(point(949));
    }
    return out;
}
} // namespace quant::study
