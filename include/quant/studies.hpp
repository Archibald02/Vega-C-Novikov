#pragma once
#include "research.hpp"
#include <map>

namespace quant::study {
using Series = std::vector<double>;
using Matrix = std::vector<Series>;
using History = std::vector<Bar>;
using Universe = std::vector<History>;

struct Template {
    std::string name;
    Strategy rules;
};
struct Score {
    std::string name;
    Metrics metrics;
};
/** Immutable templates shared by the visual editor and comparative backtests. */
const std::vector<Template> &templates();
/** Use the visible range and original execution model. No automatic selection. */
std::vector<Score> compare_templates(const History &bars, const SimConfig &settings,
                                     const std::atomic<bool> *cancel = nullptr);
struct RelativeRisk {
    double alpha = unavailable(), beta = unavailable(), treynor = unavailable(), omega = unavailable(),
           ulcer = unavailable(), tracking_error = unavailable(), information = unavailable();
};
/** Matched strictly positive equity curves including initial capital. Rates are per bar. */
RelativeRisk relative_risk(const Series &equity, const Series &benchmark, double risk_free = 0);
struct Diagnostics {
    double jarque_bera = unavailable(), ljung_box = unavailable(), arch_lm = unavailable();
    int lags = 4;
};
struct Prediction {
    int p = 0, q = 0;
    double aic = 0, bic = 0, mae = 0, rmse = 0, mase = unavailable(), next = 0;
    Series predictions;
    Diagnostics residuals;
};
struct Volatility {
    std::string model;
    double omega = 0, alpha = 0, beta = 0, gamma = 0, next = unavailable(), log_likelihood = unavailable();
    Series sigma;
};
struct Forecast {
    std::size_t training = 0, change_point = 0;
    double var95 = 0, es95 = 0, cusum = unavailable();
    std::vector<Prediction> candidates;
    std::vector<Volatility> volatility;
    Series p05, median, p95;
};
/** Population moments, Ljung-Box Q(4) and Engle LM(4) with an intercept. */
Diagnostics diagnostics(const Series &residuals);
/** ARIMA(p,1,q) with drift. Same training dates for every order, sequential one-step errors.
 * Volatility and Monte Carlo use observed log returns. No annualisation. */
Forecast forecast(const History &bars, bool bic, unsigned seed, const std::atomic<bool> *cancel = nullptr);
/** Two-stage conditional correlation for two already aligned log-return series.
 * Empty result on degenerate residuals. Otherwise alpha, beta and next correlation.
 * Parameters are estimated only from the supplied window, on a bounded grid. */
Series dynamic_correlation(const Series &left, const Series &right,
                           const std::atomic<bool> *cancel = nullptr);

struct Allocation {
    Series weights;
    double mean = 0, sigma = 0;
};
struct Markets {
    std::size_t observations = 0, pair_observations = 0;
    double alpha = unavailable(), beta = unavailable(), eg = unavailable(), critical = unavailable(),
           hedge = unavailable();
    Series rolling, spread, pair_equity;
    int pair_fills = 0;
    std::vector<Allocation> frontier;
    Allocation parity;
};
/** Long-only mean/variance frontier and equal risk budgets on exactly matched simple returns.
 * Regression and pairs use only asset 0 and the selected peer, regardless of gaps in other assets.
 * Pair hedge fixed on the first 60% of shared observations, executed at subsequent opens. */
Markets markets(const Universe &assets, int window, double cost, const std::atomic<bool> *cancel = nullptr,
                std::size_t peer = 1);
struct Action {
    std::int64_t effective, known;
    double cash_per_old_share = 0, shares_per_old_share = 1;
};
/** Reinvest gross dividends on the ex-date close. Events must be known before its open. */
Series total_return_index(const History &bars, const std::vector<Action> &events);
struct Scenario {
    std::string name;
    Series equity;
    Metrics metrics;
};
struct Contract {
    std::string symbol;
    std::int64_t lot = 1;
    double tick = 0;
};
struct Trials {
    bool portfolio_unavailable = false;
    std::vector<Scenario> comparison;
    Matrix grid;
    std::vector<int> fast, slow;
    SimResult base;
    Series regimes, portfolio, honest, hindsight;
    std::vector<int> regime_counts;
    double first_loss_fee = unavailable();
    int excluded = 0;
};
/** Research-only overlays on a copy of the original config. Existing projects keep their model. */
Trials trials(const Universe &assets, const SimConfig &config, int stages, double trailing, int omit,
              const std::atomic<bool> *cancel = nullptr, const std::vector<Contract> &contracts = {});
} // namespace quant::study
