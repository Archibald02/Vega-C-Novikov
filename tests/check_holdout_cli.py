"""Exercise the actual console entry point and compare it with the GUI snapshot."""

import json
import math
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path


DEFAULT_DATA = Path(__file__).resolve().parents[1] / "docs" / "examples" / "demo"
FRACTION_TOLERANCE = 1e-9


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8"))


def utc(milliseconds):
    return datetime.fromtimestamp(int(milliseconds) / 1000, tz=timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def run(command, input_text=None):
    return subprocess.run(command, input=input_text, capture_output=True, encoding="utf-8", timeout=10)


def check_demo(executable, data, input_text):
    snapshot = read_json(data / "example.qps.json")
    protocol = read_json(data / "protocol.json")
    settings = snapshot["research"]["settings"]
    holdout = snapshot["research"]["reference"]["holdout"]
    assert protocol["bars"] == len(snapshot["bars"])
    assert protocol["split"] == settings["holdout_split"] and protocol["gap"] == settings["holdout_gap"]
    assert (protocol["bars"], protocol["split"], protocol["gap"]) == (480, 384, 5)

    generated = run([sys.executable, str(data / "export_cli_input.py")])
    assert generated.returncode == 0, generated.stderr
    assert generated.stdout == input_text, "Regenerate example.sma from the canonical snapshot"

    result = run([executable, str(data / "example.sma")])
    assert result.returncode == 0 and not result.stderr, result.stderr
    via_stdin = run([executable], input_text)
    assert via_stdin.returncode == 0 and not via_stdin.stderr, via_stdin.stderr
    assert via_stdin.stdout == result.stdout
    header, dates, count, columns, sma, baseline = result.stdout.splitlines()
    assert header == "Dataset: DEMO"
    assert dates == f"Final period UTC: [{utc(holdout['test']['start'])}, {utc(holdout['test']['times'][-1])})"
    assert count == "Candles: 91"
    assert columns == "Model | Net return (%) | Max drawdown (%)"
    assert (holdout["frozen"]["fast"], holdout["frozen"]["slow"]) == (5, 20)
    for row, name, reference in (
        (sma, "SMA 5/20", holdout["test"]),
        (baseline, "Buy and hold", holdout["baseline"]),
    ):
        label, net_return, drawdown = row.split(" | ")
        assert label == name
        assert reference["equity"][0] == protocol["cash"]
        curve_return = reference["equity"][-1] / reference["equity"][0] - 1
        for observed, expected, from_curve in zip(
            (float(net_return) / 100, float(drawdown) / 100),
            reference["metrics"][:2],
            (curve_return, max(reference["drawdowns"])),
        ):
            assert math.isclose(expected, from_curve, rel_tol=0, abs_tol=FRACTION_TOLERANCE)
            assert math.isclose(observed, expected, rel_tol=0, abs_tol=FRACTION_TOLERANCE), (name, observed, expected)
    print(result.stdout, end="")


def check_invalid(executable, data, input_text):
    lines = input_text.splitlines()
    invalid_price = lines[3].split()
    invalid_price[3] = "-1"
    wrong_geometry = [" ".join(invalid_price), *lines[4:]]
    for corrupted, reason in (
        (input_text.replace("QPL-SMA-1", "UNKNOWN", 1), "Expected QPL-SMA-1"),
        ("\n".join(lines[:-1]), "Missing candle 480"),
        ("\n".join([*lines[:3], *wrong_geometry]), "Invalid OHLC price"),
        (input_text + "unexpected", "Extra data"),
        (input_text.replace("DEMO 480 384 5", "DEMO 480 384 100", 1), "test >=10 after gap"),
        ("X" * (1024 * 1024 + 1), "Input exceeds 1 MiB"),
    ):
        result = run([executable, "-"], corrupted)
        assert result.returncode != 0 and not result.stdout and reason in result.stderr, result
    missing = run([executable, str(data / "nonexistent.sma")])
    assert missing.returncode != 0 and "Cannot open input file" in missing.stderr, missing


if __name__ == "__main__":
    scenario, exe, *paths = sys.argv[1:]
    data_directory = Path(paths[0]) if paths else DEFAULT_DATA
    text = (data_directory / "example.sma").read_text(encoding="ascii")
    {"demo": check_demo, "invalid_input": check_invalid}[scenario](exe, data_directory, text)
