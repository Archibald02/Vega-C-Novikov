#pragma once
#include "econometrics.hpp"
#include "quant/portfolio.hpp"
#include "quant/studies.hpp"
#include <algorithm>
#include <array>
#include <numeric>
#include <set>

namespace basket {
using W = std::array<double, 3>;
using Cov = std::array<W, 3>;
using namespace quant;

inline double dot(const W &a, const W &b) { return std::inner_product(a.begin(), a.end(), b.begin(), 0.); }
inline double variance(const Cov &c, const W &w) {
    double v = 0;
    for (int i = 0; i < 3; ++i)
        v += w[i] * dot(c[i], w);
    return std::max(0., v);
}
// Single linkage on three assets. The closest pair forms one cluster.
inline W hierarchical(const Cov &c) {
    int a = 0, b = 1;
    double best = -2;
    for (int i = 0; i < 3; ++i)
        for (int j = i + 1; j < 3; ++j) {
            const auto rho = c[i][j] / std::sqrt(c[i][i] * c[j][j]);
            if (rho > best) {
                best = rho;
                a = i;
                b = j;
            }
        }
    const int other = 3 - a - b;
    W w{};
    w[a] = c[b][b] / (c[a][a] + c[b][b]);
    w[b] = 1 - w[a];
    const auto v = variance(c, w);
    const double pair = c[other][other] / (c[other][other] + v);
    w[a] *= pair;
    w[b] *= pair;
    w[other] = 1 - pair;
    return w;
}
// Equal prior, one relative view on assets A and B. The uncertainty of the
// view equals its prior variance. Project unconstrained weights to the simplex.
inline W posterior(const Cov &c, double view) {
    const W prior{1. / 3, 1. / 3, 1. / 3};
    const double risk = c[0][0] + c[1][1] - 2 * c[0][1];
    if (risk <= 1e-16)
        throw std::invalid_argument("Degenerate view");
    const double adjustment = (view / 2.5 - dot(c[0], prior) + dot(c[1], prior)) / (2 * risk);
    W w{prior[0] + adjustment, prior[1] - adjustment, prior[2]};
    double lo = *std::min_element(w.begin(), w.end()) - 1, hi = *std::max_element(w.begin(), w.end());
    for (int i = 0; i < 80; ++i) {
        double m = (lo + hi) / 2, sum = 0;
        for (auto v : w)
            sum += std::max(0., v - m);
        if (sum > 1)
            lo = m;
        else
            hi = m;
    }
    for (auto &v : w)
        v = std::max(0., v - hi);
    return w;
}
// Exhaustive long-only 5 percentage point grid. Average of the worst ceil(5%)
// observations. This is a discrete approximation, not a continuous LP.
inline W min_tail(const std::vector<W> &r) {
    W best{};
    double min_loss = INFINITY;
    const auto k = (r.size() + 19) / 20;
    std::vector<double> losses(r.size());
    for (int i = 0; i <= 20; ++i)
        for (int j = 0; j <= 20 - i; ++j) {
            W w{i / 20., j / 20., (20 - i - j) / 20.};
            std::transform(r.begin(), r.end(), losses.begin(), [&](const W &row) { return -dot(row, w); });
            std::nth_element(losses.begin(), losses.begin() + k, losses.end(), std::greater<double>());
            const double loss = std::accumulate(losses.begin(), losses.begin() + k, 0.) / k;
            if (loss < min_loss) {
                min_loss = loss;
                best = w;
            }
        }
    return best;
}
inline void run(bool scenario) {
    std::string bytes(1024 * 1024 + 1, '\0');
    std::cin.read(bytes.data(), bytes.size());
    if (std::cin.bad() || std::cin.gcount() >= std::streamsize(bytes.size()))
        throw std::invalid_argument("Size");
    bytes.resize(std::cin.gcount());
    std::istringstream in(bytes);
    PortfolioConfig cfg;
    int mode, view, shock, inflation, stop;
    qpl::read_row(in, "config", mode, view, shock, inflation, cfg.rebalance_every, cfg.max_drawdown,
                  cfg.daily_loss, cfg.commission_rate, stop);
    if (mode < 0 || mode > 4 || view < -100 || view > 100 || shock < -100 || shock > 100 || inflation < 0 ||
        inflation > 100 || stop < 0 || stop > 500)
        throw std::invalid_argument("Settings");
    cfg.max_weight = .8;
    cfg.manual_stop_after = stop;
    std::vector<PortfolioAsset> assets(3);
    if (scenario) {
        qpl::read_row(in, "limits", cfg.max_weight, cfg.group_limit);
        if (!(cfg.max_weight > 0 && cfg.max_weight <= .8 && cfg.group_limit >= 0 && cfg.group_limit <= 1))
            throw std::invalid_argument("Limits");
    }
    std::set<std::string> names;
    for (auto &a : assets) {
        int n;
        qpl::read_row(in, "asset", a.symbol, n);
        if (a.symbol.empty() || a.symbol.size() > 12 ||
            a.symbol.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") != std::string::npos ||
            !names.insert(a.symbol).second || n < 80 || n > 500)
            throw std::invalid_argument("Asset");
        if (scenario) {
            int sector;
            qpl::read_row(in, "sector and event", sector, a.action_day, a.dividend, a.split_factor);
            if (sector < 1 || sector > 12)
                throw std::invalid_argument("Sector");
            a.group = std::to_string(sector);
        }
        a.bars.resize(n);
        a.tick_size = .01;
        for (auto &b : a.bars)
            qpl::read_row(in, "bar", b.time, b.end, b.open, b.high, b.low, b.close, b.volume,
                          b.utc_offset_seconds);
    }
    in >> std::ws;
    if (!in.eof())
        throw std::invalid_argument("Trailing input");
    const auto schedule = portfolio_schedule(assets);
    if (schedule.frames.size() < 80)
        throw std::invalid_argument("Intersection");
    // Preserve input order for the relative view, despite sorted execution.
    auto index = [&](int j) { return std::distance(names.begin(), names.find(assets[j].symbol)); };
    const auto split = schedule.frames.size() * 4 / 5;
    std::vector<std::vector<Bar>> prefix(3);
    std::vector<W> returns;
    W mean{};
    for (int j = 0; j < 3; ++j) {
        assets[j].bars.clear();
        for (std::size_t i = 0; i < schedule.frames.size(); ++i)
            (i < split ? prefix[j] : assets[j].bars).push_back(schedule.frames[i][index(j)]);
    }
    for (std::size_t i = 1; i < split; ++i) {
        W row{};
        for (int j = 0; j < 3; ++j) {
            row[j] = prefix[j][i].close / prefix[j][i - 1].close - 1;
            mean[j] += row[j] / (split - 1);
        }
        returns.push_back(row);
    }
    Cov c{};
    for (auto &row : returns)
        for (int j = 0; j < 3; ++j)
            for (int k = 0; k < 3; ++k)
                c[j][k] += (row[j] - mean[j]) * (row[k] - mean[k]) / (returns.size() - 1);
    W w{1. / 3, 1. / 3, 1. / 3};
    if (mode)
        for (int i = 0; i < 3; ++i)
            if (c[i][i] < 1e-16)
                throw std::invalid_argument("Zero variance");
    if (mode == 1)
        w = hierarchical(c);
    if (mode == 2)
        w = posterior(c, view / 10000.);
    if (mode == 3)
        w = min_tail(returns);
    const auto markets = study::markets(prefix, 20, 0);
    if (mode == 4) {
        if (markets.parity.weights.size() != 3)
            throw std::invalid_argument("Parity");
        std::copy_n(markets.parity.weights.begin(), 3, w.begin());
    }
    for (int j = 0; j < 3; ++j) {
        if (assets[j].action_day > int(assets[j].bars.size()))
            throw std::invalid_argument("Event outside test period");
        assets[j].weight = std::min(cfg.max_weight, .8 * w[j]);
    }
    // Scale each over-limit group proportionally. Unallocated cash stays in reserve.
    for (int j = 0; j < 3; ++j) {
        double sum = 0;
        for (const auto &a : assets)
            if (a.group == assets[j].group)
                sum += a.weight;
        w[j] = assets[j].weight;
        if (cfg.group_limit > 0 && sum > cfg.group_limit)
            w[j] *= cfg.group_limit / sum;
    }
    for (int j = 0; j < 3; ++j)
        assets[j].weight = w[j];
    const auto r = portfolio_backtest(assets, cfg);
    const auto base = portfolio_baseline(assets, cfg);
    auto fixed = cfg;
    fixed.rebalance_every = 0;
    const auto passive = portfolio_backtest(assets, fixed);
    const auto rho = aligned_correlation(prefix);
    const double v = variance(c, w);
    std::cout << std::setprecision(17) << R"({"version":1,"train":)" << split << R"(,"days":)"
              << r.common_bars << R"(,"cash":)" << r.cash << R"(,"fees":)" << r.fees << R"(,"turnover":)"
              << r.turnover << R"(,"net":)" << r.total_return << R"(,"loss":)" << r.max_drawdown
              << R"(,"halt":")" << r.halt_reason << R"(","baseline":)" << base.total_return << R"(,"real":)"
              << (1 + r.total_return) / (1 + inflation / 100.) - 1 << R"(,"positions":[)";
    double shocked = r.cash;
    for (int j = 0; j < 3; ++j) {
        const auto &p = r.positions.at(index(j));
        if (j)
            std::cout << ',';
        shocked += p.value * (1 + (j == 0 ? shock / 100. : 0));
        std::cout << R"({"symbol":")" << p.symbol << R"(","weight":)" << assets[j].weight << R"(,"units":)"
                  << p.units << R"(,"value":)" << p.value << R"(,"pnl":)" << p.pnl << R"(,"risk":)";
        number(v > 1e-16 ? w[j] * dot(c[j], w) / v : unavailable());
        std::cout << R"(,"dividends":)" << p.dividends;
        std::cout << R"(,"excluded":)" << schedule.excluded[index(j)] << R"(,"rho":)";
        array(rho.matrix[j]);
        std::cout << '}';
    }
    std::cout << R"(],"shocked":)" << shocked << R"(,"equity":)";
    array(r.equity);
    std::cout << R"(,"times":[)" << r.start_time;
    for (auto t : r.times)
        std::cout << ',' << t;
    std::cout << R"(],"frontier":[)";
    bool comma = false;
    for (auto &point : markets.frontier) {
        if (comma)
            std::cout << ',';
        array(std::vector<double>{point.mean, point.sigma});
        comma = true;
    }
    std::cout << R"(],"passive":)";
    array(std::vector<double>{passive.total_return, passive.fees, passive.turnover});
    std::cout << R"(,"dependence":)";
    array(diagnostics::dependence(returns));
    std::cout << R"(,"system":)";
    try {
        econ::Rows logs;
        for (std::size_t i = 0; i < split; ++i)
            logs.push_back(
                {std::log(prefix[0][i].close), std::log(prefix[1][i].close), std::log(prefix[2][i].close)});
        const auto sys = econ::fit(logs);
        auto row = [](const W &w) { array(std::vector<double>(w.begin(), w.end())); };
        std::cout << R"({"trace":)";
        row(sys.trace);
        std::cout << R"(,"beta":)";
        row(sys.beta);
        std::cout << R"(,"alpha":)";
        row(sys.loadings);
        std::cout << R"(,"pca":)";
        row(sys.pca);
        std::cout << R"(,"share":)";
        row(sys.variance_share);
        std::cout << R"(,"f":)";
        number(sys.granger);
        std::cout << R"(,"p":)";
        number(sys.p);
        std::cout << R"(,"var":[)";
        for (int i = 0; i < 3; i++) {
            if (i)
                std::cout << ',';
            row(sys.coefficients[i]);
        }
        std::cout << R"(],"irf":[)";
        for (int i = 0; i <= 5; i++) {
            if (i)
                std::cout << ',';
            row(sys.impulses[i]);
        }
        std::cout << "]}";
    } catch (const std::invalid_argument &) {
        std::cout << "null";
    }
    std::vector<std::vector<double>> returns_all(3);
    for (int j = 0; j < 3; ++j)
        for (std::size_t i = 1; i < schedule.frames.size(); ++i)
            returns_all[j].push_back(
                std::log(schedule.frames[i][index(j)].close / schedule.frames[i - 1][index(j)].close));
    std::cout << R"(,"dcc":)";
    array(study::dynamic_correlation(
        std::vector<double>(returns_all[0].begin(), returns_all[0].begin() + split - 1),
        std::vector<double>(returns_all[1].begin(), returns_all[1].begin() + split - 1)));
    std::cout << R"(,"arimax":)";
    array(series_lab::forecast(returns_all, split - 1, false, true));
    std::cout << R"(,"sarimax":)";
    array(series_lab::forecast(returns_all, split - 1, true, true));
    std::cout << R"(,"events":[)";
    comma = false;
    for (auto &entry : r.journal)
        if (entry.quantity) {
            if (comma)
                std::cout << ',';
            std::cout << '[' << entry.time << ",\"" << entry.symbol << "\"," << entry.quantity << ','
                      << entry.price << ',' << entry.fee << ']';
            comma = true;
        }
    std::cout << "]}\n";
}
} // namespace basket
