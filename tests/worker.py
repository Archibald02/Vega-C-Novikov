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
