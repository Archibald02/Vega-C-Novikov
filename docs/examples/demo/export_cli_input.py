"""Export the checked-in DEMO snapshot to the console's QPL-SMA-1 format."""

import json
import sys
from pathlib import Path


EXECUTION_FIELDS = ("cash", "commission", "fixed", "spread", "slippage", "allocation", "lot", "tick")
SMA_SETTINGS = {
    "annual": 0, "buy_hold": False, "cooldown_bars": 0, "daily": 1, "delay": 0, "drawdown": 1,
    "entry_confirmation": 1, "exit_confirmation": 1, "fast": 10, "higher_exit": False, "higher_factor": 0,
    "higher_fast": 2, "higher_slow": 5, "liquidate": True, "max_entries": 10, "max_holding_bars": 0,
    "partial_fraction": 0.5, "partial_target": 0, "participation": 0, "pessimistic": True,
    "risk": 1, "slow": 30, "stop": 0, "target": 0, "window": 20,
}


def matches_crossover(group, comparison):
    if group["all"] is not True or group["expression"]:
        return False
    active = [rule[:3] for rule in group["rules"] if rule[4]]
    return active == [[2, 3, comparison]]  # FastSma, SlowSma, CrossAbove/CrossBelow


def export(snapshot):
    if snapshot["schema"] != 8 or snapshot["engine"] != "qpl-single-backtest-v5":
        raise ValueError("Expected the schema-8 research snapshot")
    if snapshot["source"] != "СИНТЕТИЧЕСКИЙ ПРИМЕР DEMO, НЕ MOEX":
        raise ValueError("Expected the canonical synthetic DEMO")
    config = snapshot["config"]
    if (
        set(config) != set(SMA_SETTINGS) | set(EXECUTION_FIELDS) | {"entry", "exit"}
        or any(config[name] != value for name, value in SMA_SETTINGS.items())
        or not matches_crossover(config["entry"], 2)
        or not matches_crossover(config["exit"], 3)
    ):
        raise ValueError("Snapshot settings cannot be represented in QPL-SMA-1")

    bars = snapshot["bars"]
    settings = snapshot["research"]["settings"]
    header = ("DEMO", len(bars), settings["holdout_split"], settings["holdout_gap"])
    execution = tuple(config[name] for name in EXECUTION_FIELDS)
    rows = (header, execution, *bars)
    return "QPL-SMA-1\n" + "".join(" ".join(map(str, row)) + "\n" for row in rows)


def main():
    snapshot_path = Path(__file__).with_name("example.qps.json")
    try:
        content = export(json.loads(snapshot_path.read_text(encoding="utf-8")))
    except (OSError, ValueError, KeyError, IndexError, TypeError) as error:
        print(f"export_cli_input: {error}", file=sys.stderr)
        return 1
    sys.stdout.buffer.write(content.encode("ascii"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
