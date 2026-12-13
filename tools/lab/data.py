"""Explicitly separated synthetic and official data paths."""
from datetime import date, timedelta
import numpy as np


def demo(n=480, seed=42):
    if not 200 <= n <= 1500:
        raise ValueError('Expected 200..1500 observations')
    random = np.random.default_rng(seed)
    common = random.normal(.0001, .008, n)
    innovations = random.normal(0, .006, (n, 3)) + common[:, None]
    innovations[n//3:n//2] *= 1.8
    prices = np.array([100., 75., 120.])*np.exp(np.cumsum(innovations, axis=0))
    return prices, {'source': 'ДЕМО · синтетические ряды', 'symbols': ['A', 'B', 'C'],
                    'seed': seed, 'dates': [str(date(2020, 1, 1)+timedelta(days=i)) for i in range(n)]}


def official():
    from tools.moex_study import SYMBOLS, load
    rows = [dict(load(symbol)) for symbol in SYMBOLS]
    days = sorted(set.intersection(*(set(source) for source in rows)))
    if len(days)<1000:
        raise ValueError('Insufficient common dates')
    prices = np.array([[source[day][3] for source in rows] for day in days], dtype=float)
    return prices, {'source': 'MOEX ISS · TQBR · архив за 2020–2024, без корректировок',
                    'symbols': list(SYMBOLS), 'dates': [str(d) for d in days]}
