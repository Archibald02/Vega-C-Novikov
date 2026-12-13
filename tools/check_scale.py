"""Exercise the same fixed path on Linux. Reject wrong equity and gross time/RSS regressions."""
import json
import math
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
history = json.loads((root/'docs/performance/scale.json').read_text())['points']
output = []
for reference in history:
    size = reference['bars']
    count, cpu, rss, balance = map(float, subprocess.check_output(
        [sys.argv[1], str(size)], timeout=40, text=True).split())
    baseline = reference['7.0.0']
    if (count != size or not math.isclose(balance, reference['equity'], rel_tol=1e-8)
            or not 0 < cpu < max(.75, 8*baseline['cpu_ms'])
            or not 0 < rss < max(16., 3*baseline['rss_mib'])):
        raise SystemExit(f'Unexpected result for {size} bars, {balance=}, {cpu=}, {rss=}')
    output.append({'bars':size,'cpu_ms':cpu,'rss_mib':rss,'equity':balance})
print(json.dumps(output, indent=2))
