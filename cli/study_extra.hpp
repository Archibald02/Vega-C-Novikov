#pragma once
#include "quant/studies.hpp"
#include <numeric>

namespace extra {
using namespace quant;
using S = std::vector<double>;
inline double normal(double x) { return .5 * std::erfc(-x / std::sqrt(2.)); }
inline double inverse(double p) {
    double a = -10, b = 10;
    for (int i = 0; i < 70; ++i) {
        double m = (a + b) * .5;
        if (normal(m) < p)
            a = m;
        else
            b = m;
    }
    return (a + b) * .5;
}
inline double score(const S &v) {
    double m = std::accumulate(v.begin(), v.end(), 0.) / v.size(), s = 0;
    for (double x : v)
        s += (x - m) * (x - m);
    return s > 1e-20 ? m / std::sqrt(s / (v.size() - 1)) : 0;
}
// Six disjoint blocks of precomputed strategy returns, twenty complementary splits.
inline S overfit(const std::vector<S> &matrix) {
    if (matrix.size() < 2 || matrix[0].size() < 60)
        return {unavailable(), unavailable()};
    const auto block = matrix[0].size() / 6;
    int bad = 0;
    for (int mask = 0; mask < 64; ++mask) {
        int count = 0;
        for (int i = 0; i < 6; ++i)
            count += (mask >> i) & 1;
        if (count != 3)
            continue;
        S a, b;
        for (const auto &v : matrix) {
            S left, right;
            for (std::size_t i = 0; i < block * 6; ++i)
                ((mask & (1 << (i / block))) ? left : right).push_back(v[i]);
            a.push_back(score(left));
            b.push_back(score(right));
        }
        const double picked = b[std::max_element(a.begin(), a.end()) - a.begin()];
        double rank = .5;
        for (double x : b)
            rank += x < picked ? 1 : x == picked ? .5 : 0;
        bad += rank <= (b.size() + 1) * .5;
    }
    S scores;
    for (const auto &v : matrix)
        scores.push_back(score(v));
    auto best = std::max_element(scores.begin(), scores.end());
    const S &x = matrix[best - scores.begin()];
    double n = scores.size(), m = std::accumulate(scores.begin(), scores.end(), 0.) / n, ss = 0;
    for (double s : scores)
        ss += (s - m) * (s - m);
    constexpr double gamma = .5772156649;
    double expected = std::sqrt(ss / (n - 1)) *
                      ((1 - gamma) * inverse(1 - 1 / n) + gamma * inverse(1 - 1 / (n * std::exp(1.))));
    m = std::accumulate(x.begin(), x.end(), 0.) / x.size();
    double a = 0, b = 0, c = 0;
    for (auto v : x) {
        v -= m;
        a += v * v;
        b += v * v * v;
        c += v * v * v * v;
    }
    a /= x.size();
    b /= x.size();
    c /= x.size();
    if (a < 1e-24)
        return {bad / 20., unavailable()};
    double sr = *best, den = 1 - b / std::pow(a, 1.5) * sr + (c / (a * a) - 1) * sr * sr / 4;
    return {bad / 20.,
            den > 0 ? normal((sr - expected) * std::sqrt(x.size() - 1) / std::sqrt(den)) : unavailable()};
}
// Each fold starts with a fresh account. Exclude six bars on both sides
// of every block, including its indicator history, before simulating.
using Blocks = std::array<S, 6>;
inline S blocked(const std::vector<Blocks> &matrix, int held) {
    S result;
    if (matrix.empty())
        return result;
    for (int a = 0; a < 6; ++a) {
        for (int b = held == 1 ? a : a + 1; b < (held == 1 ? a + 1 : 6); ++b) {
            double best = -INFINITY, selected = 0;
            for (const auto &blocks : matrix) {
                S fit;
                for (int i = 0; i < 6; ++i)
                    if (i != a && i != b)
                        fit.insert(fit.end(), blocks[i].begin(), blocks[i].end());
                const double z = score(fit);
                if (z > best) {
                    best = z;
                    double wealth = 1;
                    for (int i = 0; i < 6; ++i)
                        if (i == a || i == b)
                            for (double value : blocks[i])
                                wealth *= 1 + value;
                    selected = wealth - 1;
                }
            }
            result.push_back(selected);
        }
    }
    return result;
}
inline void compare(const std::vector<Bar> &train, SimConfig cfg) {
    std::vector<S> matrix;
    std::vector<Blocks> isolated;
    std::array<std::vector<Bar>, 6> windows;
    if (train.size() >= 300)
        for (std::size_t j = 0; j < windows.size(); ++j)
            windows[j].assign(train.begin() + train.size() * j / 6 + 6,
                              train.begin() + train.size() * (j + 1) / 6 - 6);
    std::cout << R"(,"templates":[)";
    int index = 0;
    for (const auto &t : study::templates()) {
        const int id = index++;
        if (std::max(t.rules.slow, t.rules.indicator_window) + 1 >= int(train.size()))
            continue;
        cfg.strategy = t.rules;
        auto r = backtest(train, cfg);
        if (!matrix.empty())
            std::cout << ',';
        std::cout << "[" << id << ",\"" << t.name << "\"," << r.metrics.total_return << ','
                  << r.metrics.max_drawdown << ',' << r.metrics.fills << ']';
        S v;
        for (std::size_t i = 1; i < r.equity.size(); ++i)
            v.push_back(r.equity[i - 1] > 0 ? r.equity[i] / r.equity[i - 1] - 1 : 0);
        matrix.push_back(std::move(v));
        if (windows[0].size() >= std::size_t(std::max(t.rules.slow, t.rules.indicator_window)) + 10) {
            Blocks blocks;
            for (std::size_t j = 0; j < windows.size(); ++j) {
                const auto segment = backtest(windows[j], cfg);
                for (std::size_t i = 1; i < segment.equity.size(); ++i) {
                    const double prev = segment.equity[i - 1];
                    blocks[j].push_back(prev > 0 ? segment.equity[i] / prev - 1 : 0);
                }
            }
            isolated.push_back(std::move(blocks));
        }
    }
    std::cout << R"(],"selection":)";
    array(overfit(matrix));
    std::cout << R"(,"purged":)";
    array(blocked(isolated, 1));
    std::cout << R"(,"combinations":)";
    array(blocked(isolated, 2));
}
inline void forecast_report(const std::vector<Bar> &bars) {
    std::cout << R"(,"forecast":)";
    study::Forecast f;
    try {
        f = study::forecast(bars, true, 42);
    } catch (const std::exception &) {
        std::cout << "null";
        return;
    }
    std::cout << R"({"train":)" << f.training << R"(,"arima":[)";
    bool comma = false;
    for (auto &p : f.candidates) {
        if (comma)
            std::cout << ',';
        array(S{double(p.p), double(p.q), p.aic, p.bic, p.mae, p.rmse, p.mase, p.next,
                p.residuals.jarque_bera, p.residuals.ljung_box, p.residuals.arch_lm});
        comma = true;
    }
    std::cout << R"(],"sigma":)";
    S sigmas;
    for (const auto &v : f.volatility)
        sigmas.push_back(v.next);
    array(sigmas);
    std::cout << R"(,"risk":)";
    array(S{f.var95, f.es95, f.cusum, double(f.change_point)});
    std::cout << R"(,"low":)";
    array(f.p05);
    std::cout << R"(,"mid":)";
    array(f.median);
    std::cout << R"(,"high":)";
    array(f.p95);
    std::cout << '}';
}
inline void settings(SimConfig &cfg, const std::string &line) {
    int id, stop, target, optimistic, cap, partial, hold;
    std::istringstream in(line);
    if (line.size() > 256 ||
        !(in >> id >> stop >> target >> optimistic >> cfg.signal_delay >> cap >> partial >> hold) ||
        id < -1 || id >= int(study::templates().size()) || stop < 0 || stop > 90 || target < 0 ||
        target > 90 || optimistic < 0 || optimistic > 1 || cap < 0 || cap > 100 || partial < 0 ||
        partial > 90 || hold < 0 || hold > 500)
        throw std::invalid_argument("Model");
    cfg.stop_fraction = stop * .01;
    cfg.target_fraction = target * .01;
    cfg.pessimistic = !optimistic;
    cfg.participation = cap * .01;
    cfg.partial_target_fraction = partial * .01;
    cfg.max_holding_bars = hold;
    if (id >= 0)
        cfg.strategy = study::templates().at(id).rules;
    for (auto *g : {&cfg.strategy.entry, &cfg.strategy.exit}) {
        int join, feature, op, value;
        if (!(in >> join >> feature >> op >> value) || join < 0 || join > 2 || feature < 1 ||
            feature > 13 || op < 0 || op > 3 || value < -100000 || value > 100000)
            throw std::invalid_argument("Filter");
        if (join) {
            g->all = join == 1;
            g->rules.push_back({static_cast<Feature>(feature), Feature::Constant, static_cast<Compare>(op),
                                double(value), true});
        }
    }
    in >> std::ws;
    if (!in.eof())
        throw std::invalid_argument("Trailing options");
}
// Optional bounded desktop rule tree: four rows and three binary joins per side.
inline void visual(SimConfig &cfg, const std::string &line) {
    if (line.size() > 2048)
        throw std::invalid_argument("Rule payload");
    std::istringstream input(line);
    if (!(input >> cfg.entry_confirmation >> cfg.exit_confirmation >> cfg.cooldown_bars
          >> cfg.strategy.indicator_window >> cfg.allocation >> cfg.max_drawdown >> cfg.daily_loss
          >> cfg.range_spread >> cfg.volume_impact_bps >> cfg.fee_discount) ||
        cfg.strategy.indicator_window < 2 || cfg.strategy.indicator_window > 500)
        throw std::invalid_argument("Rule controls");
    for (auto *group : {&cfg.strategy.entry, &cfg.strategy.exit}) {
        std::array<int, 3> joins{};
        std::array<int, 4> opens{}, closes{};
        group->rules.clear();
        bool enabled = false;
        for (int i = 0; i < 4; ++i) {
            int lhs, rhs, op, use, link;
            double threshold;
            if (!(input >> lhs >> rhs >> op >> threshold >> use >> link >> opens[i] >> closes[i]) ||
                lhs < 1 || lhs > 13 || rhs < 0 || rhs > 13 || op < 0 || op > 3 ||
                use < 0 || use > 1 || link < 0 || link > 1)
                throw std::invalid_argument("Rule row");
            if (i)
                joins[i - 1] = link;
            group->rules.push_back({static_cast<Feature>(lhs), static_cast<Feature>(rhs),
                                    static_cast<Compare>(op), threshold, use != 0});
            enabled |= use != 0;
        }
        if (!enabled)
            throw std::invalid_argument("Empty group");
        group->expression = compile_rule_expression(joins, opens, closes);
    }
    input >> std::ws;
    if (!input.eof())
        throw std::invalid_argument("Trailing rule payload");
}
} // namespace extra
