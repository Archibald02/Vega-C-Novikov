"""Optional independent check of the desktop basket against NumPy and statsmodels."""
import json
from pathlib import Path
import subprocess
import sys
import numpy as np
from statsmodels.tsa.vector_ar.var_model import VAR
from statsmodels.tsa.vector_ar.vecm import VECM, coint_johansen

root = Path(__file__).resolve().parents[1]
sample = np.loadtxt(root / "docs/defense/example.sma", skiprows=3)
t = np.arange(len(sample))
lines = ["1 1 -15 2 20 0.2 0.05 0.0005 0"]
prices = []
for j, name in enumerate(("DEMOA", "DEMOB", "DEMOC")):
    bars = sample.copy()
    if j:
        scale = (1.3 if j == 1 else .8) * np.exp(
            .08 * np.sin(t * (.137 if j == 1 else .235)) + .025 * np.cos(t * .581 * j))
        bars[:, 2:6] *= scale[:, None]
    lines.append(f"{name} {len(bars)}")
    for b in bars:
        lines.append(" ".join(str(int(v)) if i in (0, 1, 7) else str(v) for i, v in enumerate(b)))
    prices.append(bars[:384, 5])

report = json.loads(subprocess.check_output([sys.argv[1], "basket1"], timeout=10, text=True,
                                             input="\n".join(lines) + "\n"))
s = report["system"]
p = np.log(np.array(prices).T)
v = VAR(np.diff(p, axis=0)).fit(1)
m = VECM(p, k_ar_diff=1, coint_rank=1, deterministic="co").fit()
for key, expected in [("var", v.coefs[0]), ("irf", v.irf(5).orth_irfs[:, 0, :]),
                      ("share", v.fevd(5).decomp[0, -1]), ("trace", coint_johansen(p, 0, 1).lr1),
                      ("beta", m.beta[:, 0]), ("alpha", m.alpha[:, 0])]:
    np.testing.assert_allclose(s[key], expected, atol=1e-7, rtol=1e-9)
    print(key, "OK")

# Solve the same quantile problem independently by linear programming.
from scipy.optimize import linprog
single = json.loads(subprocess.check_output([sys.argv[1], "v1"], timeout=15,
                                           input=(root / "docs/defense/example.sma").read_bytes()))
r = np.diff(p[:, 0])
n = len(r)-1
X = np.c_[np.ones(n), r[:-1], np.eye(n), -np.eye(n)]
for q, row in zip((.1, .5, .9), single["quantiles"], strict=True):
    sol = linprog(np.r_[0., 0., np.full(n, q), np.full(n, 1-q)], A_eq=X, b_eq=r[1:],
                  bounds=[(None, None), (-10, 10)] + [(0, None)] * (2*n),
                  options={"primal_feasibility_tolerance": 1e-10})
    assert sol.success
    np.testing.assert_allclose(row[:2], sol.x[:2], atol=1e-7)
    print("quantile", q, "OK")
