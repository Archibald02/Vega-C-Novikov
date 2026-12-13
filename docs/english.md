# Quant Price Live on Windows

Quant Price Live is a Russian-language teaching application for market data, backtesting and paper trading. All orders are simulated. The desktop app runs without a Python installation.

1. Download the [latest x64 release](https://github.com/Archibald02/Vega-C-Novikov/releases/latest). Verify its SHA-256. The installer has no publisher signature.
2. Extract the entire ZIP. Run **START_OFFLINE.cmd** for a disconnected session, or **quant_price_live.exe** for the normal application.
3. Open **ДЕМО студии** and select **Маршрут для новичка**. The sample uses synthetic prices. Select a triangle to inspect a simulated fill. Press F11 for chart tools.
4. For historical data, launch normally. Use **Исследование** and check the symbol, time frame, trading calendar and missing observations before drawing conclusions. Public MOEX data may be delayed.
5. Use **Отчёт…** to export an aggregate summary. Files and backup copies may reveal local data. Review them before sharing.

The optional [science module](science.md) is a separate Python 3.12 project. To run its offline sample from the root, install the packages in tools/lab/requirements.txt in a virtual environment and run `python -m tools.lab --output sample-01`. Run `python -m unittest tools.lab.checks` for numerical and time-split checks.
