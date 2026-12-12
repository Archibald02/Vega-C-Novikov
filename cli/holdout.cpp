#include "quant/robustness.hpp"

#include <cstdint>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
constexpr std::size_t max_input_bytes = 1024 * 1024;
constexpr int max_bars = 5000;

struct Experiment {
    std::string symbol;
    std::size_t split;
    std::size_t gap;
    quant::SimConfig config;
    std::vector<quant::Bar> bars;
};

template <typename... Fields>
void read_row(std::istream &input, const std::string &name, Fields &...fields) {
    std::string line;
    if (!std::getline(input, line))
        throw std::invalid_argument("Missing " + name);
    std::istringstream row(line);
    row.imbue(std::locale::classic());
    if (!(row >> ... >> fields))
        throw std::invalid_argument("Invalid " + name);
    row >> std::ws;
    if (!row.eof())
        throw std::invalid_argument("Extra fields in " + name);
}

Experiment read_experiment(std::istream &source) {
    std::string bytes(max_input_bytes + 1, '\0');
    source.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (source.bad())
        throw std::runtime_error("Cannot read input");
    const auto size = static_cast<std::size_t>(source.gcount());
    if (size > max_input_bytes)
        throw std::invalid_argument("Input exceeds 1 MiB");
    bytes.resize(size);
    std::istringstream input(bytes);

    std::string version;
    read_row(input, "format header", version);
    if (version != "QPL-SMA-1")
        throw std::invalid_argument("Expected QPL-SMA-1 format header");

    Experiment experiment{};
    int count = 0, split = 0, gap = 0;
    read_row(input, "symbol and split", experiment.symbol, count, split, gap);
    if (experiment.symbol.size() > 32 ||
        experiment.symbol.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") !=
            std::string::npos)
        throw std::invalid_argument("Invalid symbol");
    if (count < 1 || count > max_bars || split < 0 || gap < 0)
        throw std::invalid_argument("Need 1..5000 bars and non-negative split and gap");
    experiment.split = static_cast<std::size_t>(split);
    experiment.gap = static_cast<std::size_t>(gap);

    auto &config = experiment.config;
    read_row(input, "execution settings", config.initial_cash, config.commission_rate, config.fixed_fee,
             config.spread_bps, config.slippage_bps, config.allocation, config.lot, config.tick_size);
    // QPL-SMA-1 uses the ordinary crossover rules, with no price stops or risk limits below 100%.
    config.stop_fraction = config.target_fraction = 0;
    config.risk_per_trade = config.max_drawdown = config.daily_loss = 1;

    experiment.bars.resize(static_cast<std::size_t>(count));
    for (std::size_t i = 0; i < experiment.bars.size(); ++i) {
        auto &bar = experiment.bars[i];
        read_row(input, "candle " + std::to_string(i + 1), bar.time, bar.end, bar.open, bar.high, bar.low,
                 bar.close, bar.volume, bar.utc_offset_seconds);
    }
    input >> std::ws;
    if (!input.eof())
        throw std::invalid_argument("Extra data after the declared candles");
    return experiment;
}

std::string utc_timestamp(std::int64_t milliseconds) {
    const auto seconds = static_cast<std::time_t>(milliseconds / 1000);
    const auto *date = std::gmtime(&seconds);
    if (!date)
        throw std::runtime_error("Cannot format UTC timestamp");
    std::ostringstream result;
    result.imbue(std::locale::classic());
    result << std::put_time(date, "%Y-%m-%dT%H:%M:%S");
    if (const auto fraction = milliseconds % 1000; fraction != 0)
        result << '.' << std::setw(3) << std::setfill('0') << fraction;
    result << 'Z';
    return result.str();
}

void report(const Experiment &experiment, const quant::HoldoutResult &result) {
    const auto &strategy = result.frozen.strategy;
    const auto begin = utc_timestamp(result.test.start_time);
    const auto end = utc_timestamp(result.test.times.back());
    std::cout << "Dataset: " << experiment.symbol << "\nFinal period UTC: [" << begin << ", " << end
              << ")\nCandles: " << result.test.times.size()
              << "\nModel | Net return (%) | Max drawdown (%)\n"
              << std::fixed << std::setprecision(10);
    const auto print_model = [](const std::string &name, const quant::Metrics &metrics) {
        std::cout << name << " | " << metrics.total_return * 100 << " | " << metrics.max_drawdown * 100 << '\n';
    };
    print_model("SMA " + std::to_string(strategy.fast) + "/" + std::to_string(strategy.slow), result.test.metrics);
    print_model("Buy and hold", result.baseline.metrics);
}
} // namespace

int main(int argc, char **argv) {
    constexpr char usage[] = "Usage: quant_holdout [FILE|-]\nReads QPL-SMA-1 from FILE or standard input.\n";
    if (argc == 2 && std::string(argv[1]) == "--help") {
        std::cout << usage;
        return 0;
    }
    if (argc > 2) {
        std::cerr << usage;
        return 2;
    }
    try {
        std::ifstream file;
        std::istream *source = &std::cin;
        if (argc == 2 && std::string(argv[1]) != "-") {
            file.open(argv[1], std::ios::binary);
            if (!file)
                throw std::runtime_error("Cannot open input file");
            source = &file;
        }
        std::cout.imbue(std::locale::classic());
        const auto experiment = read_experiment(*source);
        const auto result = quant::final_holdout(experiment.bars, experiment.config, experiment.split, experiment.gap);
        report(experiment, result);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "quant_holdout: " << error.what() << '\n';
        return 1;
    }
}
