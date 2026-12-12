// Standalone Linux probe, deliberately buildable against release 6.18.1 as well.
#include "quant/research.hpp"
#include <algorithm>
#include <cmath>
#include <ctime>
#include <iostream>
#include <fstream>
#include <sstream>

int main(int argc, char **argv) {
    if (argc != 2)
        return 2;
    const int n = std::stoi(argv[1]);
    if (n < 100 || n > 5000)
        return 2;
    std::vector<quant::Bar> bars;
    for (int i = 0; i < n; ++i) {
        const double x = 100 + .01 * i + 5 * std::sin(i * .177) + std::cos(i * .31);
        const auto t = 1704142800000LL + 86400000LL * i;
        bars.push_back({t, t + 86400000, x, x + 1, x - 1, x, 50000, 10800});
    }
    quant::SimConfig c;
    double final = 0;
    std::vector<double> samples;
    for (int pass = 0; pass < 10; ++pass) {
        const auto start = std::clock();
        for (int run = 0; run < 20; ++run)
            final = quant::backtest(bars, c, 0, true).equity.back();
        if (pass)
            samples.push_back(1000. * (std::clock() - start) / CLOCKS_PER_SEC / 20);
    }
    std::sort(samples.begin(), samples.end());
    // Linux ru_maxrss may include the launching process before exec().
    std::ifstream status("/proc/self/status");
    std::string line;
    long peak_kib = 0;
    while (std::getline(status, line)) {
        if (line.rfind("VmHWM:", 0) == 0)
            std::istringstream(line.substr(6)) >> peak_kib;
    }
    if (peak_kib <= 0)
        return 1;
    std::cout.precision(12);
    std::cout << n << ' ' << samples[4] << ' ' << peak_kib / 1024.0 << ' ' << final << '\n';
}
