"""Render the published DEMO holdout chart from its checked-in snapshot."""

import json
from datetime import datetime
from pathlib import Path
from zoneinfo import ZoneInfo

import matplotlib

matplotlib.use("Agg")

import matplotlib.dates as mdates
import matplotlib.pyplot as plt
from matplotlib.ticker import FuncFormatter


MOSCOW = ZoneInfo("Europe/Moscow")
MONTHS = ("янв", "фев", "мар", "апр", "май", "июн",
          "июл", "авг", "сен", "окт", "ноя", "дек")
DEMO = Path(__file__).resolve().parent


def chart_timestamp(milliseconds):
    return datetime.fromtimestamp(int(milliseconds) / 1000, tz=MOSCOW)


def month_label(value, _position):
    return MONTHS[mdates.num2date(value, tz=MOSCOW).month - 1]


def main():
    snapshot = json.loads((DEMO / "example.qps.json").read_text(encoding="utf-8"))
    holdout = snapshot["research"]["reference"]["holdout"]
    models = (
        (holdout["test"], "SMA 5/20", "#145c9e", "-"),
        (holdout["baseline"], "Купить и держать", "#a74426", "--"),
    )
    figure, (equity, drawdown) = plt.subplots(2, 1, sharex=True, figsize=(9.4, 5.5), layout="constrained")
    figure.get_layout_engine().set(w_pad=0.14, h_pad=0.1)
    figure.suptitle("Финальная проверка на синтетических данных DEMO", fontsize=15, fontweight="bold")
    for model, label, color, line_style in models:
        dates = [chart_timestamp(value) for value in [model["start"], *model["times"]]]
        options = dict(color=color, linestyle=line_style, linewidth=1.8, label=label)
        equity.plot(dates, model["equity"], **options)
        drawdown.plot(dates, [value * 100 for value in model["drawdowns"]], **options)

    equity.set_ylabel("Капитал, ₽")
    equity.yaxis.set_major_formatter(FuncFormatter(lambda value, _: f"{value:,.0f}".replace(",", " ")))
    equity.legend(loc="upper right", frameon=False, ncols=2)
    drawdown.set_ylabel("Просадка, %")
    drawdown.set_xlabel("2025 год, московское время")
    drawdown.set_ylim(bottom=0)
    drawdown.invert_yaxis()
    drawdown.xaxis.set_major_locator(mdates.MonthLocator(tz=MOSCOW))
    drawdown.xaxis.set_major_formatter(FuncFormatter(month_label))
    for axis in (equity, drawdown):
        axis.spines[["top", "right"]].set_visible(False)
        axis.grid(axis="y", color="#dce4ec", linewidth=0.8)
        axis.set_axisbelow(True)

    figure.savefig(DEMO.parents[1] / "media" / "holdout-result.png", dpi=150)
    plt.close(figure)


if __name__ == "__main__":
    main()
