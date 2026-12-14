"""Exercise the public process boundary without a shell, network or real quotes."""
import json
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[1] / "docs/defense"
data = (root / "example.sma").read_bytes()
reference = json.loads((root / "result.json").read_bytes())

def run(args, body=data, ok=True):
    p = subprocess.run([sys.argv[1], *args], input=body, capture_output=True, timeout=10)
    if not ok:
        assert p.returncode and not p.stdout
        assert json.loads(p.stderr) == {"version": 1, "error": "invalid_experiment"}
        return
    assert not p.returncode and not p.stderr
    return json.loads(p.stdout)

r = run(["v1"])
assert (r["version"], r["fast"], r["slow"], r["start"]) == (1, 5, 20, 389)
assert len(r["features"]) == 480 and len(r["dates"]) == 91
for model, key in (("test", "strategy"), ("base", "baseline")):
    assert abs(r[model]["net"] - reference[key + "_return"]) < 1e-9
    assert abs(r[model]["loss"] - reference[key + "_drawdown"]) < 1e-9
    assert len(r[model]["equity"]) == len(r[model]["drawdowns"]) == 92
assert r["test"]["events"][0][1] == 772
assert run(["v1","5","20"]) == r
assert run(["v1","10","40"])["fast"] == 10
for args in ([], ["v2"], ["v1","5"], ["v1","10","10"], ["v1","2","101"]):
    run(args, ok=False)
for body in (b"", data+b"private", b"x"*1048577):
    run(["v1"], body, False)

# Extra diagnostics must not modify the final-period reference.
assert len(r["templates"]) == 35
assert len(r["forecast"]["arima"]) == 6
assert len(r["forecast"]["sigma"]) == 3
assert len(r["forecast"]["mid"]) == 30
assert len(r["ohlc"]) == 480
assert 0 <= r["selection"][0] <= 1
assert len(r["seasonal"]) == 5
assert abs(r["kalman"][1] - 0.008214043195428034) < 1e-10
assert abs(r["seasonal"][1] - 0.0013988599862925532) < 1e-7
assert len(r["test"]["reasons"]) == len(r["test"]["events"])
basic = "-1 0 0 0 0 0 0 0 0 5 1 30 0 5 0 70"
assert run(["v2", "5", "20", basic]) == r
run(["v2", "5", "20", basic + " 8"], ok=False)
run(["v2", "5", "20", "900" + basic[2:]], ok=False)
run(["basket1"], data, False)
run(["basket1"], b"0 0 0 0 20 0.2 0.05 0 0\nAAA 501\n", False)
assert len(r["regimes"]) == 479
assert all(0 <= value <= 1 for value in r["regimes"])
assert len(r["purged"]) == 6 and len(r["combinations"]) == 15
assert len(r["quantiles"]) == 3
assert abs(r["quantiles"][1][1] - 0.9806859868) < 1e-6
