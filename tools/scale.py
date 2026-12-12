"""Same-host CPU and peak process RSS comparison. Two prebuilt Linux probes."""
from pathlib import Path
import argparse
import json
import platform
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument('baseline')
parser.add_argument('candidate')
parser.add_argument('output', type=Path)
args = parser.parse_args()
args.output.mkdir(exist_ok=True, parents=True)
metrics = {'system': platform.system() + ' ' + platform.machine(),
           'method': '9 x 20 backtests with traces, median CPU per run, peak RSS per process', 'points': []}
for size in [100, 500, 1000, 2000, 3500, 5000]:
    row = {'bars': size}
    for key, binary in (('6.18.1', args.baseline), ('7.0.0', args.candidate)):
        n, ms, mb, equity = subprocess.check_output([binary, str(size)], text=True, timeout=60).split()
        if int(n) != size or float(ms) <= 0 or float(mb) <= 0:
            raise ValueError('Invalid measurement')
        if 'equity' in row and abs(row['equity']-float(equity)) > 1e-6:
            raise ValueError('Different strategy result')
        row['equity'] = float(equity)
        row[key] = {'cpu_ms': float(ms), 'rss_mib': float(mb)}
    metrics['points'].append(row)
(args.output/'scale.json').write_text(json.dumps(metrics, indent=2)+'\n')
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
fig, panels = plt.subplots(1, 2, figsize=(11, 3.6), layout='constrained')
for ax, name, title in zip(panels, ['cpu_ms', 'rss_mib'], ['Время CPU за прогон, мс', 'Пиковая память процесса, МиБ']):
    for label, color in [('6.18.1', '#6b7d95'), ('7.0.0', '#00816f')]:
        ax.plot([r['bars'] for r in metrics['points']], [r[label][name] for r in metrics['points']],
                linewidth=2, marker='o', label=label, color=color)
    ax.set_ylim(bottom=0)
    ax.set_title(title, loc='left', weight='bold')
    ax.set_xlabel('Закрытые свечи')
    ax.legend(frameon=False)
    ax.grid(alpha=.22)
    ax.spines[['top','right']].set_visible(False)
fig.savefig(args.output/'scale.png', dpi=130)
