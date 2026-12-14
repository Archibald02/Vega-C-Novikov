#include "experiment.hpp"

namespace {
using qpl::Experiment;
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
        const auto experiment = qpl::read_experiment(*source);
        const auto result = quant::final_holdout(experiment.bars, experiment.config, experiment.split, experiment.gap);
        report(experiment, result);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "quant_holdout: " << error.what() << '\n';
        return 1;
    }
}
