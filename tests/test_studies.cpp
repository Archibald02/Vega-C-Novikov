#include "quant/studies.hpp"
#include <algorithm>
#include <cmath>
#include <doctest/doctest.h>
#include <numeric>
namespace {
using namespace quant::study;
History history(int n = 150, double phase = 0) {
    History b;
    for (int i = 0; i < n; ++i) {
        const double p = 100 + .02 * i + 3 * std::sin(.25 * i + phase) + std::sin(1.4 * i + phase);
        b.push_back({1000LL * (i + 1), 1000LL * (i + 2), p, p + .1, p - .1, p, 100000});
    }
    return b;
}
TEST_CASE("Residual diagnostics agree with independent SciPy and statsmodels fixtures") {
    const auto r =
        diagnostics({1, 3, -1, 0, 2, 4, 5, 1, 0, -2, 3, 1, 4, 5, -2, -1, 1, 2, -3, 4, 2, 3, -4, 2});
    CHECK(r.jarque_bera == doctest::Approx(1.0358729598453054));
    CHECK(r.ljung_box == doctest::Approx(4.37643186601828));
    CHECK(r.arch_lm == doctest::Approx(6.992858479236855));
    CHECK(std::isnan(diagnostics(Series(50, 2)).arch_lm));
}
TEST_CASE("Model selection and forecasts cannot see the observation being predicted") {
    auto b = history();
    const auto f = forecast(b, true, 42);
    REQUIRE(f.training == 120);
    REQUIRE(f.candidates.size() == 6);
    REQUIRE(f.volatility.size() == 3);
    for (const auto &v : f.volatility) {
        CHECK(v.sigma.size() == 149);
        CHECK(v.next > 0);
        CHECK(std::isfinite(v.log_likelihood));
    }
    CHECK(f.es95 >= f.var95);
    REQUIRE(f.median.size() == 30);
    for (int j = 0; j < 30; ++j) {
        CHECK(f.p05[j] <= f.median[j]);
        CHECK(f.median[j] <= f.p95[j]);
    }
    b[135].high = b[135].close = 150;
    const auto other = forecast(b, true, 42);
    for (int i = 0; i < 6; ++i) {
        const auto &m = f.candidates[i];
        CHECK(m.bic == other.candidates[i].bic);
        REQUIRE(m.predictions.size() == 30);
        CHECK(m.predictions[15] == other.candidates[i].predictions[15]);
        CHECK(m.rmse != other.candidates[i].rmse);
        if (i)
            CHECK(m.bic >= f.candidates[i - 1].bic);
    }
    std::atomic<bool> cancel{true};
    CHECK_THROWS(forecast(b, true, 42, &cancel));
    CHECK_THROWS(forecast(history(49), false, 42));
    CHECK_THROWS(forecast(history(5001), false, 42));
}
TEST_CASE("Market studies intersect endpoints and use only training for hedge fit") {
    auto a = history(), b = history(150, .4);
    auto equal = markets({a, a}, 20, 0);
    CHECK(equal.beta == doctest::Approx(1));
    CHECK(equal.alpha == doctest::Approx(0));
    CHECK(equal.rolling.at(0) == doctest::Approx(1));
    auto fit = markets({a, b}, 20, 0);
    REQUIRE(fit.frontier.size() == 13);
    REQUIRE(fit.parity.weights.size() == 2);
    for (auto &p : fit.frontier) {
        CHECK(std::accumulate(p.weights.begin(), p.weights.end(), 0.) == doctest::Approx(1));
        CHECK(*std::min_element(p.weights.begin(), p.weights.end()) >= 0);
        CHECK(p.sigma >= fit.frontier.front().sigma - 1e-9);
    }
    b[125].close = b[125].high = 132;
    auto altered = markets({a, b}, 20, 0);
    CHECK(fit.eg == altered.eg);
    CHECK(fit.hedge == altered.hedge);
    REQUIRE_FALSE(fit.pair_equity.empty());
    CHECK(fit.pair_equity.front() == altered.pair_equity.front());
    b.erase(b.begin() + 6);
    CHECK(markets({a, b}, 20, 0).observations == 147);
}
TEST_CASE("Third-symbol gaps cannot shrink a selected pair or alter the hedge") {
    const auto a = history(), b = history(150, .7);
    const auto pair = markets({a, b}, 20, .0001);
    const auto basket = markets({a, history(3), b}, 20, .0001, nullptr, 2);
    CHECK(basket.observations == 2);
    CHECK(basket.frontier.empty());
    CHECK(basket.pair_observations == 149);
    CHECK(basket.rolling == pair.rolling);
    CHECK(basket.pair_equity == pair.pair_equity);
    CHECK(basket.hedge == pair.hedge);
    CHECK_THROWS(markets({a, b}, 20, 0, nullptr, 2));
    const std::vector<Contract> contracts{{"FIRST", 1000000, .05}, {"OTHER", 1000000, .01}};
    auto result = trials({a, b}, {}, 1, 0, 0, nullptr, contracts);
    REQUIRE(result.portfolio.size() == 151);
    CHECK(*std::min_element(result.portfolio.begin(), result.portfolio.end()) == 100000);
    CHECK(*std::max_element(result.portfolio.begin(), result.portfolio.end()) == 100000);
    auto invalid = contracts;
    invalid[0].lot = 0;
    result = trials({a, b}, {}, 1, 0, 0, nullptr, invalid);
    CHECK(result.portfolio_unavailable);
    CHECK_FALSE(result.comparison.empty());
    CHECK_THROWS(trials({a}, {}, 1, 0, 0, nullptr, contracts));
}
TEST_CASE("Benchmark analytics agree with independent NumPy sample estimates") {
    const Series a{100, 110, 99, 120, 105}, b{100, 108, 100, 110, 102};
    const auto m = relative_risk(a, b, .001);
    CHECK(m.beta == doctest::Approx(1.6723498911260972));
    CHECK(m.alpha == doctest::Approx(.008572711905853939));
    CHECK(m.treynor == doctest::Approx(.012425810615690213));
    CHECK(m.omega == doctest::Approx(1.3661727406220798));
    CHECK(m.ulcer == doctest::Approx(.0800390529679106));
    CHECK(m.tracking_error == doctest::Approx(.07222383555998246));
    CHECK(m.information == doctest::Approx(.18665084215091224));
    CHECK(std::isnan(relative_risk(a, a).information));
    CHECK(std::isnan(relative_risk(a, Series(5, 1.)).beta));
    CHECK_THROWS(relative_risk(a, {1, 2}));
    CHECK_THROWS(relative_risk(a, {1, 2, 0, 3, 4}));
    CHECK_THROWS(relative_risk(a, b, -1));
}
TEST_CASE("Preset comparison reuses exactly the displayed strategy and respects cancellation") {
    const auto b = history();
    const auto scores = compare_templates(b, {});
    REQUIRE(templates().size() == 35);
    REQUIRE(scores.size() == 35);
    for (std::size_t i = 0; i < scores.size(); ++i) {
        quant::SimConfig config;
        config.strategy = templates()[i].rules;
        CHECK(scores[i].metrics.total_return == quant::backtest(b, config).metrics.total_return);
    }
    std::atomic<bool> cancel{true};
    CHECK_THROWS(compare_templates(b, {}, &cancel));
    CHECK(compare_templates(history(50), {}).size() < 35);
}
TEST_CASE("Rolling windows match scalar cross-products with odd and even lengths") {
    const auto a = history(201), b = history(201, 1.5);
    for (int w : {3, 15, 16, 17, 57, 100, 199}) {
        const auto output = markets({a, b}, w, 0);
        REQUIRE(output.rolling.size() == 201 - w);
        for (std::size_t i = 0; i < output.rolling.size(); ++i) {
            long double sx = 0, sy = 0, xx = 0, yy = 0, xy = 0;
            for (int k = 0; k < w; ++k) {
                const auto j = i + k;
                const long double x = a[j + 1].close / a[j].close - 1, y = b[j + 1].close / b[j].close - 1;
                sx += x;
                sy += y;
                xx += x * x;
                yy += y * y;
                xy += x * y;
            }
            auto expected = (xy - sx * sy / w) / std::sqrt((xx - sx * sx / w) * (yy - sy * sy / w));
            CHECK(std::abs(output.rolling[i] - expected) < 1e-10);
        }
    }
}
TEST_CASE("Known corporate events compensate dividend and split but reject late or duplicate data") {
    History b = {{100, 200, 100, 100, 100, 100}, {200, 300, 49, 49, 49, 49}, {300, 400, 50, 50, 50, 50}};
    Action event{200, 150, 2, 2};
    CHECK(total_return_index(b, {event}).at(1) == doctest::Approx(100));
    CHECK_THROWS(total_return_index(b, {event, event}));
    event.known = 201;
    CHECK_THROWS(total_return_index(b, {event}));
}
TEST_CASE("Trial cache matches the engine; portfolio accepts bounded expressions; cancellation") {
    auto b = history();
    quant::SimConfig cfg;
    auto &entry = cfg.strategy.entry;
    entry.rules.push_back({quant::Feature::Close, quant::Feature::Constant, quant::Compare::Above, 99, true});
    entry.expression = {0, 1, -2};
    auto r = trials({b, history(150, 1)}, cfg, 3, .02, 2);
    REQUIRE(r.comparison.size() == 4);
    CHECK(r.comparison.front().equity == quant::backtest(b, cfg).equity);
    CHECK(r.grid.size() == 8);
    CHECK(r.excluded == 2);
    CHECK(r.portfolio.size() == 151);
    CHECK(r.hindsight.back() > r.honest.back());
    std::atomic<bool> cancel{true};
    CHECK_THROWS(trials({b}, cfg, 1, 0, 1, &cancel));
    CHECK_THROWS(trials({b}, cfg, 5, 0, 1));
}
TEST_CASE("Multiple stages and trailing stop use previous closes only") {
    quant::SimConfig cfg;
    cfg.strategy.buy_hold = true;
    cfg.strategy.exit = {};
    cfg.commission_rate = cfg.spread_bps = cfg.slippage_bps = cfg.stop_fraction = cfg.target_fraction = 0;
    cfg.partial_target_fraction = .01;
    auto b = history(60);
    for (int i = 0; i < 60; ++i) {
        auto &v = b[i];
        v.open = v.low = v.high = v.close = 100 + std::min(i, 6);
    }
    b[0].high = 1000;
    auto r = trials({b}, cfg, 3, .03, 0);
    CHECK(r.comparison.front().metrics.partial_fills == 1);
    CHECK(r.comparison[2].metrics.partial_fills == 3);
    b[8].open = b[8].low = b[8].close = 100;
    r = trials({b}, cfg, 3, .03, 0);
    CHECK(r.comparison[2].equity[10] == r.comparison[2].equity[9]);
}
} // namespace

TEST_CASE("Conditional correlation rejects singular inputs and is symmetric") {
    using namespace quant::study;
    Series a,b;
    for (int i = 0; i < 150; i++) {
        a.push_back(.01 * std::sin(.22 * i));
        b.push_back(.01 * std::cos(.17 * i) + .5 * a.back());
    }
    const auto x = dynamic_correlation(a, b), y = dynamic_correlation(b, a);
    REQUIRE(x.size() == 3);
    REQUIRE(y.size() == 3);
    CHECK(x[0] + x[1] < 1);
    CHECK(std::abs(x[2]) <= 1);
    CHECK(x[2] == doctest::Approx(y[2]));
    CHECK(dynamic_correlation(a, a).empty());
    CHECK(dynamic_correlation(a, Series(a.size(), 0)).empty());
    std::atomic<bool> stop{true};
    CHECK_THROWS_AS(dynamic_correlation(a, b, &stop), std::runtime_error);
    CHECK_THROWS_AS(dynamic_correlation(a, {}), std::invalid_argument);
}
