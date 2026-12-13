"""Long-only teaching portfolios. Never use test returns in weight estimation."""
import numpy as np
from scipy.cluster.hierarchy import leaves_list, linkage
from scipy.optimize import linprog, minimize
from scipy.spatial.distance import squareform
from scipy.sparse import csr_matrix, diags, eye, hstack, vstack


def hrp(cov):
    """Hierarchical risk parity using single linkage and recursive bisection."""
    std = np.sqrt(np.diag(cov))
    corr = cov/np.outer(std, std)
    distance = np.sqrt(np.maximum(0., (1-np.clip(corr, -1, 1))/2))
    order = leaves_list(linkage(squareform(distance, checks=False), method='single'))
    w = np.ones(len(cov))

    def variance(group):
        block = cov[np.ix_(group, group)]
        inv = 1/np.diag(block)
        return inv @ block @ inv / inv.sum()**2
    def split(group):
        if len(group) < 2:
            return
        a, b = np.array_split(group, 2)
        va, vb = variance(a), variance(b)
        w[a] *= vb/(va+vb)
        w[b] *= va/(va+vb)
        split(a)
        split(b)
    split(order)
    return w


def budget(weights, groups, cap):
    """Euclidean projection to the sector-capped simplex."""
    w = np.asarray(weights, dtype=float)
    if len(groups) != len(w) or not .01 <= cap <= 1 or len(set(groups))*cap < 1-1e-9:
        raise ValueError('Infeasible sector budget')
    exposure = np.array([[float(g == name) for g in groups] for name in sorted(set(groups))])
    res = minimize(lambda z: .5*np.sum((z-w)**2), np.full(len(w), 1/len(w)),
                   jac=lambda z: z-w, bounds=[(0, 1)]*len(w), method='SLSQP',
                   constraints=[{'type': 'eq', 'fun': lambda z: z.sum()-1},
                                {'type': 'ineq', 'fun': lambda z: cap-exposure@z}],
                   options={'ftol': 1e-12})
    if not res.success or np.max(exposure@res.x) > cap+1e-7:
        raise ValueError('Projection failed')
    return res.x


def black_litterman(cov, view):
    """One explicit view: asset 0 minus asset 1. Equal-weight equilibrium, risk aversion 2.5."""
    prior = 2.5*cov @ np.full(len(cov), 1/len(cov))
    p = np.array([1., -1., 0.])
    tau = .05*cov
    observation_error = p @ tau @ p
    mean = prior + tau @ p * (view-p@prior)/(p@tau@p + observation_error)
    unconstrained = np.linalg.solve(2.5*cov, mean)
    return budget(unconstrained, range(3), 1.)


def minimum_returns_risk(r, method, groups, cap):
    """Exact LP on prefix. Drawdown uses cumulative simple P&L, not compounded wealth."""
    n, k = r.shape
    sectors = csr_matrix([[float(g == name) for g in groups] for name in sorted(set(groups))])
    if method == 'CVaR':
        # Minimize z + average positive excess loss over a 5% tail.
        matrix = hstack([-r, -np.ones((n, 1)), -eye(n)])
        cost = np.r_[np.zeros(k), 1., np.full(n, 1/(.05*n))]
        bounds = [(0., 1.)]*k+[(None, None)]+[(0., None)]*n
    elif method == 'MaxDD':
        # Peak >= 0 and every cumulative return to date. D >= peak - current cumulative.
        cumulative = np.cumsum(r, axis=0)
        delta = diags([-np.ones(n), np.ones(n-1)], [0, -1], shape=(n, n))
        matrix = vstack([hstack([cumulative, csr_matrix((n, 1)), -eye(n)]),
                         hstack([csr_matrix((n, k+1)), delta]),
                         hstack([-cumulative, -np.ones((n, 1)), eye(n)])])
        cost = np.r_[np.zeros(k), 1., np.zeros(n)]
        bounds = [(0., 1.)]*k+[(0., None)]*(n+1)
    else:
        raise ValueError('Unknown objective')
    constraints = vstack([matrix, hstack([sectors, csr_matrix((sectors.shape[0], n+1))])])
    optimum = linprog(cost, A_ub=constraints, b_ub=np.r_[np.zeros(matrix.shape[0]), np.full(sectors.shape[0], cap)],
                      A_eq=[np.r_[np.ones(k), np.zeros(n+1)]], b_eq=[1.], bounds=bounds, method='highs')
    if not optimum.success:
        raise ValueError('LP failed')
    return optimum.x[:k]


def simulate(test, weights, fees, rebalance, threshold=.05):
    """Buy at first close. Rebalance after the return and charge proportional turnover."""
    held = weights.copy()
    wealth = [1., 1.-fees]
    turnover = 1.
    for t, row in enumerate(test):
        gross = held * (1+row)
        value = wealth[-1]*gross.sum()
        held = gross/gross.sum()
        if rebalance and t+1 < len(test) and np.max(abs(held-weights)) > threshold:
            traded = np.abs(held-weights).sum()
            turnover += traded
            value *= 1-traded*fees
            held = weights.copy()
        wealth.append(value)
    curve = np.array(wealth)
    return {'net': curve[-1]-1., 'max_drawdown': (1-curve/np.maximum.accumulate(curve)).max(),
            'turnover': turnover}


def experiment(prices, cut, groups, cap, view, shock):
    returns = prices[1:]/prices[:-1]-1
    train, test = returns[:cut], returns[cut+1:]
    if len(train) < 100 or len(test) < 10 or len(shock)!=3 or not np.isfinite(shock).all():
        raise ValueError('Incomplete study')
    cov = np.cov(train, rowvar=False)+np.eye(3)*1e-10
    models = {'Equal': budget(np.full(3, 1/3), groups, cap),
              'HRP': budget(hrp(cov), groups, cap),
              'BlackLitterman': budget(black_litterman(cov, view), groups, cap)}
    for objective in ['CVaR', 'MaxDD']:
        models[objective] = minimum_returns_risk(train, objective, groups, cap)
    summaries = {}
    for name, w in models.items():
        contributions = w*(cov@w)/(w@cov@w)
        matched = test@w
        market = test.mean(axis=1)
        design = np.column_stack((np.ones(len(test)), market, test[:, 1]-test[:, 2]))
        coefficients = np.linalg.lstsq(design, matched, rcond=None)[0]
        summaries[name] = {'weights': w, 'risk_contributions': contributions, 'hhi': w@w,
                           'shock': w @ shock, 'worst_training_bar': (train@w).min(),
                           'market_spread_attribution': coefficients*design.mean(axis=0),
                           'fixed': simulate(test, w, .0008, False),
                           'drift_5pp': simulate(test, w, .0008, True)}
    return summaries
