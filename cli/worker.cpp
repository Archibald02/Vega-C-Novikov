#include "quant/portfolio.hpp"
#include "quant/studies.hpp"
#include <functional>
#include "experiment.hpp"
#include "quant/bootstrap.hpp"
#include <cmath>
#include <charconv>

namespace {
int period(const std::string &s) {
    int v = 0;
    const auto end = s.data() + s.size();
    const auto r = std::from_chars(s.data(), end, v);
    if (r.ec != std::errc{} || r.ptr != end || v < 2 || v > 100)
        throw std::invalid_argument("period");
    return v;
}
void number(double v) {
    if (std::isfinite(v))
        std::cout << v;
    else
        std::cout << "null";
}
template <class T> void array(const std::vector<T> &values) {
    std::cout << '[';
    bool comma = false;
    for (const auto value : values) {
        if (comma)
            std::cout << ',';
        number(value);
        comma = true;
    }
    std::cout << ']';
}
void model(const quant::SimResult &r) {
    std::cout << R"({"net":)" << r.metrics.total_return << R"(,"loss":)" << r.metrics.max_drawdown
              << R"(,"fees":)" << r.metrics.fees << R"(,"turnover":)" << r.metrics.turnover
              << R"(,"equity":)";
    array(r.equity);
    std::cout << R"(,"ratios":)";
    array(std::vector<double>{r.metrics.sharpe, r.metrics.sortino, r.metrics.calmar,
                              r.metrics.execution_cost});
    std::cout << R"(,"drawdowns":)";
    array(r.drawdowns);
    std::cout << R"(,"events":[)";
    bool comma = false;
    for (const auto &entry : r.journal) {
        if (!entry.quantity)
            continue;
        if (comma)
            std::cout << ',';
        std::cout << '[' << entry.time << ',' << entry.quantity << ',' << entry.price << ',' << entry.cash
                  << ']';
        comma = true;
    }
    std::cout << R"(],"reasons":[)";
    comma = false;
    for (const auto &entry : r.journal)
        if (entry.quantity) {
            if (comma)
                std::cout << ',';
            std::cout << std::quoted(entry.reason);
            comma = true;
        }
    std::cout << "]}";
}
} // namespace

#include "timeseries.hpp"
#include "diagnostics.hpp"
#include "basket.hpp"
#include "study_extra.hpp"
// One bounded stdin experiment per process. Closing the process cancels all work.
int main(int argc, char **argv) {
    try {
        if (argc == 2 && (std::string(argv[1]) == "basket1" || std::string(argv[1]) == "basket2")) {
            basket::run(std::string(argv[1]) == "basket2");
            return 0;
        }
        const bool visual = argc == 6 && std::string(argv[1]) == "v3";
        const bool extended = visual || (argc == 5 && std::string(argv[1]) == "v2");
        if (!extended && ((argc != 2 && argc != 4) || std::string(argv[1]) != "v1"))
            throw std::invalid_argument("version");
        auto x = qpl::read_experiment(std::cin);
        quant::validate_bars(x.bars);
        if (x.split < 60 || x.gap > 100 || x.split + x.gap + 10 > x.bars.size())
            throw std::invalid_argument("split");
        const auto start = x.split + x.gap;
        quant::HoldoutResult result;
        if (argc == 2) {
            result = quant::final_holdout(x.bars, x.config, x.split, x.gap);
        } else {
            x.config.strategy.fast = period(argv[2]);
            x.config.strategy.slow = period(argv[3]);
            if (x.config.strategy.fast >= x.config.strategy.slow || x.config.strategy.slow > int(x.split))
                throw std::invalid_argument("windows");
            if (extended)
                extra::settings(x.config, argv[4]);
            if (visual)
                extra::visual(x.config, argv[5]);
            result.frozen = x.config;
            result.test = quant::backtest(x.bars, x.config, start);
            result.baseline = quant::buy_hold(x.bars, x.config, start);
        }
        const auto &rule = result.frozen.strategy;
        const auto traced = quant::backtest(x.bars, result.frozen, start, true);
        const auto features = quant::candle_features(x.bars, rule.fast, rule.slow, rule.indicator_window);
        std::vector<double> prices;
        for (const auto &bar : x.bars)
            prices.push_back(bar.close);
        const auto stats = quant::distribution(prices);
        quant::Stationarity tests;
        try {
            tests = quant::stationarity(prices);
        } catch (const std::invalid_argument &) {
            // Degenerate series can still have a valid trading result.
        }
        const std::vector<quant::Bar> training(x.bars.begin(), x.bars.begin() + x.split);
        const auto sensitivity = quant::robustness(training, result.frozen);
        const auto simulation = quant::backtest(training, result.frozen);
        const auto bootstrap = quant::equity_bootstrap(simulation.equity);
        const auto rolling = quant::walk_forward(training, x.config, 120, 40);
        std::cout << std::setprecision(17) << R"({"version":1,"fast":)" << rule.fast << R"(,"slow":)"
                  << rule.slow << R"(,"start":)" << start << R"(,"test":)";
        model(result.test);
        std::cout << R"(,"base":)";
        model(result.baseline);
        quant::study::RelativeRisk relative;
        try {
            relative = quant::study::relative_risk(result.test.equity, result.baseline.equity);
        } catch (const std::invalid_argument &) {
            // A zero-equity path has no defined relative returns.
        }
        std::cout << R"(,"relative":)";
        array(std::vector<double>{relative.alpha, relative.beta, relative.treynor, relative.omega,
                                  relative.ulcer, relative.tracking_error, relative.information});
        std::cout << R"(,"scaling":)";
        array(diagnostics::scaling(stats.log_returns));
        std::cout << R"(,"trace":[)";
        for (std::size_t i = 0; i < traced.trace.size(); ++i) {
            const auto &t = traced.trace[i];
            if (i)
                std::cout << ',';
            std::cout << '[' << std::quoted(t.gate) << ',' << t.units_before << ',' << t.units_after << ','
                      << t.entry_streak << ',' << t.exit_streak << ',' << t.cooldown_remaining << ','
                      << t.entry_wait << ',' << t.exit_wait << ',' << t.held_bars << ']';
        }
        std::cout << R"(],"signals":[)";
        for (auto i = start; i < features.size(); ++i) {
            if (i != start)
                std::cout << ',';
            std::cout << (quant::evaluate(rule.entry, features[i - 1], features[i]) ? 1 : 0) +
                             (quant::evaluate(rule.exit, features[i - 1], features[i]) ? 2 : 0);
        }
        std::cout << R"(],"dates":)";
        array(result.test.times);
        std::cout << R"(,"features":[)";
        for (std::size_t i = 0; i < features.size(); ++i) {
            if (i)
                std::cout << ',';
            std::cout << '[' << x.bars[i].time;
            for (std::size_t j = 1; j < features[i].size(); ++j) {
                std::cout << ',';
                number(features[i][j]);
            }
            std::cout << ']';
        }
        std::cout << R"(],"stats":)";
        array(std::vector<double>{stats.mean, stats.sd, stats.q05, stats.median, stats.q95, tests.adf,
                                  tests.adf_critical5, tests.kpss});
        std::cout << R"(,"bins":)";
        array(stats.bin_counts);
        std::cout << R"(,"centers":)";
        array(stats.bin_centers);
        std::cout << R"(,"acf":)";
        array(quant::acf(stats.log_returns, 10));
        std::cout << R"(,"pacf":)";
        array(quant::pacf(stats.log_returns, 10));
        std::cout << R"(,"training":)" << simulation.metrics.total_return;
        std::cout << R"(,"resampling":)";
        array(diagnostics::resample(training, result.frozen, simulation));
        std::cout << R"(,"scenarios":)";
        try {
            const auto trials = quant::study::trials({training}, result.frozen, 2, .03, 3);
            std::vector<double> metrics;
            for (const auto &item : trials.comparison)
                metrics.push_back(item.metrics.total_return);
            metrics.push_back(double(trials.excluded));
            metrics.push_back(trials.first_loss_fee);
            metrics.insert(metrics.end(), trials.regimes.begin(), trials.regimes.end());
            array(metrics);
        } catch (const std::invalid_argument &) {
            std::cout << "[]";
        }
        std::cout << R"(,"grid":[)";
        bool comma = false;
        for (const auto &trial : sensitivity.stability) {
            if (comma)
                std::cout << ',';
            std::cout << '[' << trial.fast << ',' << trial.slow << ',';
            number(trial.metrics.total_return);
            std::cout << ']';
            comma = true;
        }
        std::cout << R"(],"stress":)";
        std::vector<double> stress;
        for (const auto &trial : sensitivity.stress)
            stress.push_back(trial.metrics.total_return);
        array(stress);
        std::cout << R"(,"bootstrap":)";
        if (bootstrap.status == quant::BootstrapStatus::Ready)
            array(std::vector<double>{bootstrap.returns[0], bootstrap.returns[1], bootstrap.returns[2],
                                      bootstrap.loss_frequency});
        else
            std::cout << "null";
        std::cout << R"(,"folds":[)";
        comma = false;
        for (const auto &fold : rolling.folds) {
            if (comma)
                std::cout << ',';
            std::cout << '[' << training.at(fold.test_begin).time << ',' << fold.fast << ',' << fold.slow
                      << ',' << fold.test_return << ']';
            comma = true;
        }
        std::cout << ']';
        std::cout << R"(,"ohlc":[)";
        for (std::size_t i = 0; i < x.bars.size(); ++i) {
            if (i)
                std::cout << ',';
            const auto &b = x.bars[i];
            array(std::vector<double>{b.open, b.high, b.low, b.close, b.volume});
        }
        std::cout << ']';
        std::cout << R"(,"kalman":)";
        array(series_lab::kalman(stats.log_returns, x.split - 1));
        std::cout << R"(,"seasonal":)";
        array(series_lab::forecast({stats.log_returns}, x.split - 1, true, false));
        std::cout << R"(,"distributionChecks":)";
        array(series_lab::diagnostics(stats.log_returns));
        std::cout << R"(,"regimes":)";
        series_lab::V parameters;
        array(series_lab::regimes(stats.log_returns, x.split - 1, parameters));
        std::cout << R"(,"regimeParameters":)";
        array(parameters);
        std::cout << R"(,"quantiles":[)";
        for (int i = 0; i < 3; i++) {
            if (i)
                std::cout << ',';
            array(series_lab::conditional_quantile(stats.log_returns, x.split - 1, .1 + i * .4));
        }
        std::cout << ']';
        extra::compare(training, result.frozen);
        extra::forecast_report(x.bars);
        std::cout << "}\n";
        return 0;
    } catch (const std::exception &) {
        std::cerr << R"({"version":1,"error":"invalid_experiment"})" << '\n';
        return 1;
    }
}
