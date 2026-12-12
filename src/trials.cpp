#include "quant/portfolio.hpp"
#include "quant/studies.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace quant::study {
// Cache lives for one immutable request. Neither the project nor another experiment can supply rows.
class TrialRunner {
    const History &bars_;
    const Strategy strategy_;
    const std::vector<Features> features_;
    const std::atomic<bool> *cancel_;

  public:
    TrialRunner(const History &bars, const Strategy &strategy, const std::atomic<bool> *cancel)
        : bars_(bars), strategy_(strategy),
          features_(candle_features(bars, strategy.fast, strategy.slow, strategy.indicator_window)),
          cancel_(cancel) {}
    SimResult run(const SimConfig &cfg, int stages = 1, double trail = 0,
                  const std::vector<std::int64_t> &skip = {}, bool trace = false) const {
        if (cfg.strategy.fast != strategy_.fast || cfg.strategy.slow != strategy_.slow ||
            cfg.strategy.indicator_window != strategy_.indicator_window)
            throw std::logic_error("Feature cache mismatch");
        PaperEngine engine(cfg, trace);
        engine.reserve_batch(bars_.size());
        engine.stages_ = stages;
        engine.trailing_ = trail;
        engine.skip_entries_ = skip;
        for (std::size_t i = 0; i < bars_.size(); ++i) {
            if (cancel_ && cancel_->load())
                throw std::runtime_error("Cancelled");
            engine.advance(bars_[i], &features_[i]);
        }
        return std::move(engine).consume_batch();
    }
};
namespace {
std::vector<std::int64_t> winners(const SimResult &full, int limit) {
    std::vector<std::pair<double, std::int64_t>> profitable;
    double net = 0;
    std::int64_t start = 0;
    for (const auto &bar : full.trace)
        for (int j = 0; j < bar.fill_count; ++j) {
            const auto &fill = bar.fills[j];
            if (!fill.quantity)
                continue;
            if (fill.quantity > 0) {
                start = bar.time;
                net = 0;
            }
            net -= fill.quantity * fill.price + fill.fee;
            if (!fill.units_after && start) {
                if (net > 0)
                    profitable.emplace_back(net, start);
                start = 0;
            }
        }
    std::sort(profitable.rbegin(), profitable.rend());
    std::vector<std::int64_t> skip;
    for (const auto &item : profitable)
        if (int(skip.size()) < limit)
            skip.push_back(item.second);
    return skip;
}
Series transfer(const Universe &assets, const SimConfig &config, const std::atomic<bool> *cancel,
                const std::vector<Contract> &contracts) {
    PortfolioConfig pc;
    pc.allow_expressions = true;
    pc.initial_cash = config.initial_cash;
    pc.commission_rate = config.commission_rate;
    pc.fixed_fee = config.fixed_fee;
    pc.slippage_bps = config.slippage_bps;
    pc.spread_bps = config.spread_bps;
    pc.daily_loss = config.daily_loss;
    pc.max_drawdown = config.max_drawdown;
    std::vector<PortfolioAsset> basket;
    for (const auto &bars : assets) {
        PortfolioAsset a;
        a.symbol = std::to_string(basket.size() + 1);
        if (!contracts.empty()) {
            const auto &contract = contracts.at(basket.size());
            a.symbol = contract.symbol;
            a.lot = contract.lot;
            a.tick_size = contract.tick;
        } else if (basket.empty()) {
            a.lot = config.lot;
            a.tick_size = config.tick_size;
        }
        a.weight = std::min(config.allocation, pc.max_invested / assets.size());
        a.bars = bars;
        a.strategy = config.strategy;
        a.use_rules = true;
        basket.push_back(std::move(a));
    }
    if (portfolio_schedule(basket).frames.empty())
        return {};
    return portfolio_backtest(basket, pc, cancel).equity;
}
} // namespace
Trials trials(const Universe &assets, const SimConfig &config, int stages, double trailing, int omit,
              const std::atomic<bool> *cancel, const std::vector<Contract> &contracts) {
    if ((!contracts.empty() && contracts.size() != assets.size()) || assets.empty() || assets.size() > 6 ||
        stages < 1 || stages > 4 || !std::isfinite(trailing) || trailing < 0 || trailing >= 1 || omit < 0 ||
        omit > 10)
        throw std::invalid_argument("Invalid trial");
    for (const auto &bars : assets)
        validate_bars(bars);
    const auto &bars = assets.front();
    if (bars.size() < 50)
        throw std::invalid_argument("Need 50 bars");
    Trials out;
    TrialRunner runner(bars, config.strategy, cancel);
    auto base = runner.run(config, 1, 0, {}, true);
    auto add = [&](const char *label, const SimResult &result) {
        out.comparison.push_back({label, result.equity, result.metrics});
    };
    add("Правила", base);
    add("Удержание", buy_hold(bars, config));
    auto overlay = config;
    if (stages > 1 && overlay.partial_target_fraction == 0)
        overlay.partial_target_fraction =
            overlay.target_fraction > 0 ? overlay.target_fraction / (stages + 1) : .01;
    add("Ступени и стоп", runner.run(overlay, stages, trailing));
    auto skip = winners(base, omit);
    out.excluded = int(skip.size());
    auto stress = runner.run(config, 1, 0, skip);
    add("Без лучших входов", stress);

    for (int bps = 0; bps <= 100; bps += 2) {
        auto scenario = config;
        scenario.commission_rate = bps / 10000.;
        if (runner.run(scenario).metrics.total_return <= 0) {
            out.first_loss_fee = bps;
            break;
        }
    }
    out.fast = {3, 5, 8, 10, 12, 15, 20, 25};
    out.slow = {10, 15, 20, 25, 30, 40, 50, 80, 100};
    for (int f : out.fast) {
        out.grid.emplace_back();
        for (int s : out.slow) {
            double value = unavailable();
            if (f < s && bars.size() > std::size_t(s + 1)) {
                auto sma = config;
                sma.strategy = Strategy{};
                sma.strategy.fast = f;
                sma.strategy.slow = s;
                value = TrialRunner(bars, sma.strategy, cancel).run(sma).metrics.total_return;
            }
            out.grid.back().push_back(value);
        }
    }
    out.regimes.assign(3, 1.);
    out.regime_counts.assign(3, 0);
    for (std::size_t i = 21; i < bars.size(); ++i) {
        const double before = bars[i - 1].close / bars[i - 21].close - 1;
        const int index = before > 0.02 ? 0 : before < -0.02 ? 1 : 2;
        if (base.equity[i] > 0) {
            out.regimes[index] *= base.equity[i + 1] / base.equity[i];
            ++out.regime_counts[index];
        }
    }
    for (int j = 0; j < 3; ++j)
        out.regimes[j] = out.regime_counts[j] ? out.regimes[j] - 1 : unavailable();
    if (assets.size() > 1) {
        try {
            out.portfolio = transfer(assets, config, cancel, contracts);
            out.portfolio_unavailable = out.portfolio.empty();
        } catch (const std::invalid_argument &) {
            out.portfolio_unavailable = true;
        }
    }
    // Isolated teaching example: causal and deliberately impossible trading on the same artificial paths.
    double previous = 0;
    out.honest = {100};
    out.hindsight = {100};
    for (int i = 0; i < 100; ++i) {
        const double r = .018 * std::sin(i * 2.3) + .007 * std::cos(i * .41);
        out.honest.push_back(out.honest.back() * (previous > 0 ? 1 + r : 1));
        out.hindsight.push_back(out.hindsight.back() * (r > 0 ? 1 + r : 1));
        previous = r;
    }
    out.base = std::move(base);
    return out;
}
} // namespace quant::study
