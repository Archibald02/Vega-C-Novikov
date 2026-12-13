"""Exploratory strategy search, isolated from the independent test suffix."""
from itertools import combinations
import numpy as np
from scipy.stats import kurtosis, norm, rankdata, skew
from sklearn.gaussian_process import GaussianProcessRegressor
from sklearn.gaussian_process.kernels import Matern

GRID = [(f, s) for f in (3, 5, 8, 10, 15, 20, 25) for s in (15, 20, 30, 50, 80) if f < s]


def trades(price, fast, slow, delay=0, skip=0, cost=.0008, positions=False):
    """Observe SMA at close t, fill at close t+1+delay, earn the next price change."""
    if not (2 <= fast < slow < len(price) and 0 <= delay <= 5 and 0 <= skip <= 100):
        raise ValueError('Strategy bounds')
    def ma(n):
        return np.r_[np.full(n-1, np.nan), np.convolve(price, np.ones(n)/n, mode='valid')]
    signal = ma(fast) > ma(slow)
    filled = np.r_[np.zeros(delay+1), signal[:-(delay+1)]].astype(float)
    if skip:
        entries = np.flatnonzero(np.diff(filled, prepend=0) > 0)
        random = np.random.default_rng(42)
        for i in entries:
            if random.integers(100) < skip:
                end = i
                while end < len(filled) and filled[end]:
                    filled[end] = 0.
                    end += 1
    held = filled[:-1]
    change = np.abs(np.diff(held, prepend=0.))
    net = (1-change*cost)*(1+held*(price[1:]/price[:-1]-1))-1
    return (net, held) if positions else net


def sharpe(r):
    sd = np.std(r, axis=0, ddof=1)
    return np.divide(np.mean(r, axis=0), sd, out=np.zeros_like(sd), where=sd > 1e-12)


def pbo(matrix):
    """Combinatorially symmetric CV, six chronological groups. Descriptive, training only."""
    n = len(matrix)//6*6
    blocks = np.arange(n).reshape(6, -1)
    worse = []
    for ids in combinations(range(6), 3):
        left = blocks[list(ids)].ravel()
        right = np.setdiff1d(np.arange(n), left)
        best = np.argmax(sharpe(matrix[left]))
        rank = rankdata(sharpe(matrix[right]))[best]
        worse.append(rank/(matrix.shape[1]+1) <= .5)
    return np.mean(worse)


def deflated(matrix):
    """DSR probability under an independent-trials approximation."""
    scores = sharpe(matrix)
    x = matrix[:, np.argmax(scores)]
    n = len(scores)
    gamma = .5772156649
    expected = np.std(scores, ddof=1)*((1-gamma)*norm.ppf(1-1/n)+gamma*norm.ppf(1-1/(n*np.e)))
    sr = scores.max()
    if x.std() < 1e-12:
        return None
    denom = 1-skew(x)*sr+(kurtosis(x, fisher=False)-1)*sr**2/4
    return norm.cdf((sr-expected)*np.sqrt(len(x)-1)/np.sqrt(denom)) if denom > 0 else None


def tune(matrix, mode):
    """Same bounded search space. No objective query sees any held-out observation."""
    params = np.array(GRID, float)/[25, 80]
    rng = np.random.default_rng(11)
    pool = list(rng.choice(len(params), size=6, replace=False))
    observed = {}
    while len(observed)<18:
        for index in pool:
            observed[int(index)] = float(sharpe(matrix[:, index]))
        if len(observed)>=18:
            break
        unseen = np.setdiff1d(np.arange(len(params)), list(observed))
        if mode == 'genetic':
            best = sorted(observed, key=observed.get, reverse=True)[:4]
            parents = rng.choice(best, size=(3, 2))
            pool = []
            for i, j in parents:
                target = params[i]*[1, 0]+params[j]*[0, 1]+rng.normal(0, .15, 2)
                index = unseen[np.argmin(np.linalg.norm(params[unseen]-target, axis=1))]
                pool.append(index)
                unseen = unseen[unseen != index]
        elif mode == 'bayes':
            gp = GaussianProcessRegressor(kernel=Matern(.3, nu=1.5), normalize_y=True,
                                          alpha=1e-5, optimizer=None)
            gp.fit(params[list(observed)], list(observed.values()))
            mean, sd = gp.predict(params[unseen], return_std=True)
            pool = [unseen[np.argmax(mean+1.5*sd)]]
        else:
            raise ValueError('Search mode')
    return max(observed, key=observed.get)


def virtual_fill(side, kind, level, quantity, candle, previous_volume, ahead=0, impact_bps=10):
    """One synthetic bar. Explicit FIFO proxy only. No claims about real queue position."""
    o, h, low, close, volume = candle
    if (side not in (-1, 1) or kind not in ('limit', 'stop') or not 0 < low <= min(o, close) <= max(o, close) <= h
            or not all(np.isfinite([*candle, level, quantity, previous_volume, ahead, impact_bps]))
            or min(ahead, volume, previous_volume, impact_bps) < 0 or level <= 0 or quantity <= 0):
        raise ValueError('Invalid virtual order')
    buy = side > 0
    activated = (low <= level if buy else h >= level) if kind=='limit' else (h >= level if buy else low <= level)
    if not activated:
        return {'quantity': 0, 'price': None}
    # Assumed 1% participation. Actual simulated liquidity is observed only after the bar.
    filled = int(min(quantity, max(0., min(previous_volume, volume)*.01-ahead)))
    if filled <= 0:
        return {'quantity': 0, 'price': None}
    slip = impact_bps*1e-4*np.sqrt(filled/previous_volume)
    if kind == 'stop':
        price = (max(o, level) if buy else min(o, level))*(1+side*slip)
    else:
        price = min(level, o*(1+slip)) if buy else max(level, o*(1-slip))
    return {'quantity': side*filled, 'price': price}


def study(price, cut):
    # Discard the same 80 warmup returns for every model. Reopen flat at the test boundary.
    matrix = np.column_stack([trades(price[:cut+1], *pair) for pair in GRID])[80:]
    if len(matrix) < 60:
        raise ValueError('Insufficient training history')
    out = {'PBO': pbo(matrix), 'DSR_approx': deflated(matrix), 'count': len(GRID)}
    for name in ['bayes', 'genetic']:
        index = tune(matrix, name)
        pair = GRID[index]
        suffix = price[cut+1:]
        def replay(start=0, **params):
            warm = price[cut+1+start-80:cut+1+start]
            segment = np.r_[warm, suffix[start:]]
            # Use only the preceding 80 closes to compute features. No positions carry into the test.
            f,s = pair
            delay, skip = params.get('delay', 0), params.get('skip', 0)
            # Empty earlier signals by starting exactly s-1 observations before the first signal.
            return trades(segment[81-s:], f, s, delay=delay, skip=skip, positions=True)
        def sliced(start=0, **params):
            outcomes, held = replay(start, **params)
            return outcomes[pair[1]-1:], held[pair[1]-1:]
        baseline, position = sliced()
        def total(r):
            return np.prod(1+r)-1
        rng = np.random.default_rng(42)
        permutation_dd = []
        # Permute complete non-flat trading episodes, not individual bars.
        starts = np.flatnonzero(np.diff(position, prepend=0.) > 0)
        episodes = np.split(baseline, starts[starts>0])
        for _ in range(100):
            shuffled = np.concatenate([episodes[i] for i in rng.permutation(len(episodes))])
            curve = np.r_[1., np.cumprod(1+shuffled)]
            permutation_dd.append(np.max(1-curve/np.maximum.accumulate(curve)))
        out[name] = {'periods': pair, 'net': total(baseline),
                     'start_shift': [total(sliced(i)[0]) for i in (0, 3, 7, 10)],
                     'delay_2': total(sliced(delay=2)[0]), 'miss_20pct': total(sliced(skip=20)[0]),
                     'worst_10_bars': np.min(np.prod(1+np.lib.stride_tricks.sliding_window_view(baseline, 10), axis=1)-1),
                     'episode_permutation_dd95': np.quantile(permutation_dd, .95)}
    return out
