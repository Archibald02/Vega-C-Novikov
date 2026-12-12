#include "quant/studies.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>
namespace quant::study {
const std::vector<Template> &templates() {
    static const auto catalogue = [] {
        std::vector<Template> out;
        using F = Feature;
        using C = Compare;
        auto rule = [](F left, C op, F right = F::Constant, double value = 0) {
            return Rule{left, right, op, value, true};
        };
        auto add = [&](std::string name, Rule in, Rule exit, int fast = 10, int slow = 30, int window = 20) {
            Strategy st;
            st.fast = fast;
            st.slow = slow;
            st.indicator_window = window;
            st.entry.rules = {in};
            st.exit.rules = {exit};
            out.push_back({std::move(name), std::move(st)});
        };
        for (const auto &pair : std::vector<std::pair<int, int>>{
                 {3, 10}, {5, 20}, {8, 21}, {10, 30}, {12, 50}, {20, 50}, {25, 80}, {50, 100}})
            add("SMA " + std::to_string(pair.first) + " / " + std::to_string(pair.second),
                rule(F::FastSma, C::CrossAbove, F::SlowSma), rule(F::FastSma, C::CrossBelow, F::SlowSma),
                pair.first, pair.second);
        for (int limit : {20, 25, 30, 35, 40}) {
            add("RSI " + std::to_string(limit) + " / " + std::to_string(100 - limit),
                rule(F::Rsi, C::Below, F::Constant, limit), rule(F::Rsi, C::Above, F::Constant, 100 - limit));
            add("RSI · возврат через " + std::to_string(limit),
                rule(F::Rsi, C::CrossAbove, F::Constant, limit),
                rule(F::Rsi, C::CrossAbove, F::Constant, 55));
        }
        for (int window : {10, 20, 40}) {
            const auto suffix = " · окно " + std::to_string(window);
            add("Отклонение −1σ" + suffix, rule(F::Zscore, C::Below, F::Constant, -1),
                rule(F::Zscore, C::Above), 10, 30, window);
            add("Отклонение −2σ" + suffix, rule(F::Zscore, C::Below, F::Constant, -2),
                rule(F::Zscore, C::Above), 10, 30, window);
            add("Цена и EMA" + suffix, rule(F::Close, C::CrossAbove, F::Ema),
                rule(F::Close, C::CrossBelow, F::Ema), 10, 30, window);
            add("Пробой верхней полосы" + suffix, rule(F::Close, C::CrossAbove, F::Upper),
                rule(F::Close, C::CrossBelow, F::Lower), 10, 30, window);
            add("Отскок от нижней полосы" + suffix, rule(F::Close, C::CrossAbove, F::Lower),
                rule(F::Close, C::CrossAbove, F::Upper), 10, 30, window);
        }
        add("MACD и сигнал", rule(F::Macd, C::CrossAbove, F::MacdSignal),
            rule(F::Macd, C::CrossBelow, F::MacdSignal));
        add("MACD через ноль", rule(F::Macd, C::CrossAbove), rule(F::Macd, C::CrossBelow));
        return out;
    }();
    return catalogue;
}
std::vector<Score> compare_templates(const History &bars, const SimConfig &settings,
                                     const std::atomic<bool> *cancel) {
    validate_bars(bars);
    std::vector<Score> scores;
    for (const auto &model : templates()) {
        if (cancel && cancel->load())
            throw std::runtime_error("Cancelled");
        if (bars.size() <= std::size_t(std::max(model.rules.slow, model.rules.indicator_window) + 1))
            continue;
        auto cfg = settings;
        cfg.strategy = model.rules;
        const auto sample = backtest(bars, cfg);
        scores.push_back({model.name, sample.metrics});
    }
    return scores;
}
RelativeRisk relative_risk(const Series &equity, const Series &benchmark, double risk_free) {
    if (equity.size() != benchmark.size() || equity.size() < 3 || equity.size() > 5001 ||
        !std::isfinite(risk_free) || risk_free <= -1 || risk_free > 1)
        throw std::invalid_argument("Invalid relative risk inputs");
    for (const auto *curve : {&equity, &benchmark})
        for (double x : *curve)
            if (!std::isfinite(x) || x < 1e-12 || x > 1e20)
                throw std::invalid_argument("Invalid equity");
    RelativeRisk out;
    double peak = equity[0], up = 0, down = 0, dd2 = 0;
    double mx = 0, my = 0, cov = 0, var_y = 0, var_diff = 0;
    for (std::size_t i = 1; i < equity.size(); ++i) {
        const double x = equity[i] / equity[i - 1] - 1 - risk_free;
        const double y = benchmark[i] / benchmark[i - 1] - 1 - risk_free;
        const double dx = x - mx, dy = y - my;
        mx += dx / i;
        my += dy / i;
        cov += dx * (y - my);
        var_y += dy * (y - my);
        var_diff += (dx - dy) * ((x - y) - (mx - my));
        peak = std::max(peak, equity[i]);
        const auto dd = 1 - equity[i] / peak;
        dd2 += dd * dd;
        up += std::max(0., x);
        down += std::max(0., -x);
    }
    const double count = double(equity.size() - 1);
    out.ulcer = std::sqrt(dd2 / count);
    out.tracking_error = std::sqrt(std::max(0., var_diff) / (count - 1));
    if (out.tracking_error > 1e-12)
        out.information = (mx - my) / out.tracking_error;
    if (down > 1e-12)
        out.omega = up / down;
    if (var_y > 1e-18) {
        out.beta = cov / var_y;
        out.alpha = mx - out.beta * my;
        if (std::abs(out.beta) > 1e-12)
            out.treynor = mx / out.beta;
    }
    return out;
}
} // namespace quant::study
