"""One-step forecasts. Preprocessing, search and estimation use the prefix only."""

import numpy as np
from scipy.optimize import minimize
from scipy.stats import norm
from sklearn.base import clone
from sklearn.cluster import KMeans
from sklearn.decomposition import PCA
from sklearn.ensemble import GradientBoostingRegressor, IsolationForest, RandomForestRegressor
from sklearn.feature_selection import SelectKBest, f_regression
from sklearn.inspection import permutation_importance
from sklearn.linear_model import (BayesianRidge, ElasticNet, Lasso, LinearRegression,
                                  LogisticRegression, Ridge)
from sklearn.model_selection import GridSearchCV, TimeSeriesSplit
from sklearn.neural_network import MLPRegressor
from sklearn.pipeline import make_pipeline
from sklearn.preprocessing import StandardScaler
from sklearn.svm import SVR
from statsmodels.regression.linear_model import OLS
from statsmodels.regression.quantile_regression import QuantReg
from statsmodels.tools import add_constant
from statsmodels.tsa.api import VAR
from statsmodels.tsa.regime_switching.markov_regression import MarkovRegression
from statsmodels.tsa.seasonal import STL
from statsmodels.tsa.statespace.sarimax import SARIMAX
from statsmodels.tsa.vector_ar.vecm import VECM, coint_johansen

COLUMNS = ['r1', 'r2', 'r3', 'mean5', 'mean20', 'std20', 'peer1', 'peer2']
GAP = 1


def design(prices):
    """Row t uses observations ending strictly before y[t]. Returns are percentage points."""
    p = np.asarray(prices, dtype=float)
    if (p.ndim != 2 or not 200 <= len(p) <= 1500 or p.shape[1] != 3
            or not np.all(np.isfinite(p)) or p.min() < 1e-6 or p.max() > 1e10):
        raise ValueError('Expected 200..1500 matched positive prices for three assets')
    r = 100 * np.diff(np.log(p), axis=0)
    hist = np.lib.stride_tricks.sliding_window_view(r[:-1, 0], 20)
    x = np.column_stack((hist[:, -1], hist[:, -2], hist[:, -3], hist[:, -5:].mean(axis=1),
                         hist.mean(axis=1), hist.std(axis=1), r[19:-1, 1:]))
    y = r[20:, 0]
    cut = len(y) * 4 // 5
    if y[:cut].std() < 1e-8:
        raise ValueError('Constant training target')
    return x, y, cut


def har_rv(intraday, train_days):
    """Rows are days, columns are consecutive intraday log returns in the same units."""
    matrix = np.asarray(intraday, dtype=float)
    if (matrix.ndim != 2 or not 2 <= matrix.shape[1] <= 1440 or not 50 <= train_days < len(matrix) <= 1500
            or not np.isfinite(matrix).all()):
        raise ValueError('Expected a bounded rectangular intraday panel')
    rv = np.sum(matrix**2, axis=1)
    if np.std(rv[:train_days]) < 1e-14:
        raise ValueError('Constant volatility series')
    lag = np.lib.stride_tricks.sliding_window_view(rv[:-1], 22)
    features = np.column_stack([np.ones(len(lag)), lag[:, -1], lag[:, -5:].mean(axis=1), lag.mean(axis=1)])
    y = rv[22:]
    cutoff = train_days-22
    coef = np.linalg.lstsq(features[:cutoff], y[:cutoff], rcond=None)[0]
    pred = features[cutoff:] @ coef
    return {'coefficients': coef, 'first_prediction': pred[0], 'mae': abs(y[cutoff:]-pred).mean(),
            'test_days': len(pred)}


def purged_splits(length, horizon=1, embargo=1):
    """Expanding validation. Remove training labels overlapping the next window and add a gap."""
    if horizon < 1 or embargo < 0 or horizon + embargo > length//5:
        raise ValueError('Invalid forecast horizon or embargo')
    return list(TimeSeriesSplit(n_splits=4, gap=horizon-1+embargo).split(np.arange(length)))


def loss_test(y, estimate):
    """Squared loss difference versus zero, Bartlett HAC(4), asymptotic two-sided DM."""
    diff = (y - estimate)**2 - y**2
    fitted = OLS(diff, np.ones((len(y), 1))).fit(cov_type='HAC', cov_kwds={'maxlags': 4, 'use_correction': False})
    if fitted.bse[0] < 1e-12:
        return None
    z = float(fitted.tvalues[0])
    return {'z': z, 'p': float(2 * norm.sf(abs(z)))}


def dynamic_correlation(r):
    """Two-stage DCC(1,1) fitted on standardized univariate GARCH residuals."""
    from arch import arch_model
    res = [arch_model(x, mean='Constant', vol='GARCH', p=1, q=1, rescale=False).fit(
        disp='off', show_warning=False, options={'maxiter': 150}) for x in r[:, :2].T]
    if any(m.convergence_flag for m in res):
        raise ValueError('GARCH did not converge')
    z = np.column_stack([m.std_resid for m in res])
    target = z.T @ z / len(z)
    if np.linalg.det(target) < 1e-9:
        raise ValueError('Singular residual covariance')

    def objective(ab, final=False):
        a, b = ab
        if min(a, b) < 0 or a+b >= 1:
            return 1e20
        q, intercept, loss = target.copy(), (1-a-b)*target, 0.
        for u in z:
            rho = q[0, 1] / np.sqrt(q[0, 0]*q[1, 1])
            denom = max(1e-12, 1-rho*rho)
            loss += np.log(denom)+(u@u-2*rho*u[0]*u[1])/denom
            q = intercept + a*np.outer(u, u) + b*q
        return q[0, 1]/np.sqrt(q[0, 0]*q[1, 1]) if final else .5*loss

    opt = minimize(objective, [.04, .88], method='SLSQP', bounds=[(0, .995)]*2,
                   constraints={'type': 'ineq', 'fun': lambda x: .999-x.sum()}, options={'maxiter': 60})
    if not opt.success or opt.x.sum() >= 1:
        raise ValueError('DCC did not converge')
    return {'alpha': opt.x[0], 'beta': opt.x[1], 'next_correlation': objective(opt.x, True)}


def diagnostics(prices, cut, x):
    """Training-only econometrics. Never use two-sided filters as validation features."""
    p = np.log(prices[:cut+21])
    r = np.diff(p, axis=0)*100
    output = {}
    failures = []
    def attempt(name, fn):
        try:
            output[name] = fn()
        except (ArithmeticError, ValueError, np.linalg.LinAlgError, RuntimeError) as error:
            failures.append([name, type(error).__name__])

    def system():
        var = VAR(r).fit(1)
        if not var.is_stable():
            raise ValueError('Unstable VAR')
        return {'VAR_A1': var.coefs[0], 'Granger_peer_to_main_p': var.test_causality(0, [1, 2]).pvalue,
                'orthogonal_IRF_5': var.irf(5).orth_irfs[:, 0, :],
                'FEVD_5': var.fevd(5).decomp[:, -1, :]}
    attempt('VAR', system)
    attempt('Johansen', lambda: johansen(p))
    attempt('VECM_assumed_rank_1', lambda: VECM(p, k_ar_diff=1, coint_rank=1, deterministic='co').fit().beta)
    attempt('DCC_GARCH', lambda: dynamic_correlation(r))

    def switching():
        result = MarkovRegression(r[:, 0], k_regimes=2, switching_variance=True).fit(maxiter=150, disp=False)
        if not result.mle_retvals['converged']:
            raise ValueError('Non-convergence')
        return result.filtered_marginal_probabilities[-1]
    attempt('Markov_filtered', switching)
    # A daily squared-return proxy is explicitly distinct from measured intraday RV.
    squared = r[:, 0]**2
    windows = np.lib.stride_tricks.sliding_window_view(squared[:-1], 22)
    xx = np.column_stack([windows[:, -1], windows[:, -5:].mean(axis=1), windows.mean(axis=1)])
    attempt('HAR_daily_proxy', lambda: OLS(squared[22:], add_constant(xx)).fit().params)
    attempt('STL_week5_residual_std', lambda: STL(p[:, 0], period=5, robust=True).fit().resid.std())
    attempt('PCA_explained', lambda: PCA(3).fit(StandardScaler().fit_transform(x[:cut])).explained_variance_ratio_)
    return output, failures


def johansen(p):
    fit = coint_johansen(p, 0, 1)
    return {'trace': fit.lr1, 'critical_95': fit.cvt[:, 1]}


def kalman(values, cut):
    """Local level with fixed variance ratio. Predict before observing this return."""
    state = 0.
    scale = np.var(values[:cut])
    variance = scale
    predictions = []
    for value in values:
        predictions.append(state)
        variance += .01*scale
        gain = variance/(variance+scale)
        state += gain*(value-state)
        variance *= 1-gain
    return np.array(predictions)


def evaluate(prices, full=True):
    x, y, cut = design(prices)
    train = slice(None, cut)
    holdout = slice(cut + GAP, None)
    result = {'train': cut, 'gap': GAP, 'test': len(y[holdout]), 'metrics': {}, 'issues': []}
    folds = purged_splits(cut, horizon=1, embargo=GAP)
    search = GridSearchCV(make_pipeline(StandardScaler(), SelectKBest(f_regression), Ridge()),
                          {'selectkbest__k': [3, 5, 8], 'ridge__alpha': [.1, 1., 10.]},
                          cv=folds, n_jobs=1, scoring='neg_mean_absolute_error', error_score='raise')
    regressors = {
        'OLS': LinearRegression(), 'Ridge': Ridge(), 'Lasso': Lasso(alpha=.03),
        'ElasticNet': ElasticNet(alpha=.04), 'BayesianRidge': BayesianRidge(),
        'RandomForest': RandomForestRegressor(n_estimators=48, max_depth=4, n_jobs=1, random_state=42),
        'GradientBoosting': GradientBoostingRegressor(n_estimators=40, max_depth=2, random_state=42),
        'SVR': SVR(C=.5), 'MLP': MLPRegressor(hidden_layer_sizes=(8,), shuffle=False,
                                            max_iter=500, random_state=42, early_stopping=False)}
    def record(name, pred, training=True):
        if not np.all(np.isfinite(pred)):
            raise ValueError('Non-finite prediction')
        error = y[holdout]-pred[holdout]
        entry = {'mae': np.mean(abs(error)), 'rmse': np.sqrt(np.mean(error**2)),
                 'dm_hac': loss_test(y[holdout], pred[holdout])}
        if training:
            entry['train_mae'] = np.mean(abs(y[train]-pred[train]))
            entry['test_minus_train_mae'] = entry['mae'] - entry['train_mae']
        entry['first_forecast'] = float(pred[cut+GAP])
        result['metrics'][name] = entry

    record('Zero', np.zeros_like(y))
    record('PreviousReturn', x[:, 0])
    record('Kalman', kalman(y, cut), False)
    for name, estimator in regressors.items():
        model = make_pipeline(StandardScaler(), clone(estimator))
        model.fit(x[train], y[train])
        record(name, model.predict(x))
    search.fit(x[train], y[train])
    best = search.best_estimator_
    # Export a portable linear model only. No pickle, executable estimator or raw observations.
    result['linear_model'] = {'schema': 'qpl.ridge.1', 'features': COLUMNS, 'mean': best[0].mean_,
                              'scale': best[0].scale_, 'indices': best[1].get_support(indices=True),
                              'intercept': best[2].intercept_, 'coefficients': best[2].coef_}
    result['search'] = search.best_params_
    record('SelectedRidge', search.predict(x))
    result['selected_features'] = list(np.array(COLUMNS)[search.best_estimator_[1].get_support()])
    importance = permutation_importance(search.best_estimator_, x[holdout], y[holdout], scoring='neg_mean_absolute_error',
                                        n_repeats=6, random_state=42, n_jobs=1)
    result['permutation_mae'] = dict(zip(COLUMNS, importance.importances_mean))
    z = StandardScaler().fit(x[train]).transform(x)
    result['mean_drift_sigma'] = dict(zip(COLUMNS, z[holdout].mean(axis=0)))
    labels = y > 0
    if labels[train].min() != labels[train].max():
        logit = LogisticRegression().fit(z[train], labels[train])
        result['logit_direction_accuracy'] = (logit.predict(z[holdout]) == labels[holdout]).mean()
    clusters = KMeans(3, n_init=10, random_state=42).fit(z[train])
    result['test_clusters'] = np.bincount(clusters.predict(z[holdout]), minlength=3)
    detector = IsolationForest(n_estimators=50, random_state=42, n_jobs=1).fit(z[train])
    result['test_anomalies'] = int((detector.predict(z[holdout]) < 0).sum())
    if full:
        result['econometrics'], issues = diagnostics(prices, cut, x)
        result['issues'].extend(issues)
        for name, order, seasonal, exog in [
                ('ARIMAX', (1, 0, 1), (0, 0, 0, 0), z[:, -2:]),
                ('SARIMA', (1, 0, 0), (1, 0, 0, 5), None),
                ('SARIMAX', (1, 0, 0), (1, 0, 0, 5), z[:, -2:])]:
            try:
                fit = SARIMAX(y[train], order=order, seasonal_order=seasonal,
                              exog=exog[train] if exog is not None else None).fit(disp=False, maxiter=120)
                if not fit.mle_retvals['converged']:
                    raise ValueError('Convergence')
                # Fixed training parameters. In-sample predictions are one-step, not smoothed.
                applied = fit.apply(y, exog=exog, refit=False)
                record(name, applied.get_prediction().predicted_mean, False)
            except (ValueError, np.linalg.LinAlgError, ArithmeticError) as error:
                result['issues'].append([name, type(error).__name__])
        for quantile in [.1, .5, .9]:
            features = add_constant(z, has_constant='add')
            q = QuantReg(y[train], features[train]).fit(q=quantile, max_iter=2000)
            miss = y[holdout]-q.predict(features[holdout])
            result[f'pinball_{quantile}'] = np.mean(np.maximum(quantile*miss, (quantile-1)*miss))
    return result


def predict_ridge(model, features):
    """Replay a portable numeric model from a result document, with strict shapes."""
    if model.get('schema') != 'qpl.ridge.1' or model.get('features') != COLUMNS:
        raise ValueError('Wrong model schema')
    raw = np.asarray(features, float)
    scale, mean = (np.asarray(model[k], float) for k in ('scale', 'mean'))
    indices = np.asarray(model['indices'])
    coefs = np.asarray(model['coefficients'], float)
    intercept = float(model['intercept'])
    if (raw.shape != (8,) or scale.shape != (8,) or mean.shape != (8,) or np.any(scale <= 0)
            or indices.dtype.kind not in 'iu' or indices.ndim != 1 or not 1 <= len(indices) <= 8
            or np.min(indices) < 0 or np.max(indices) >= 8 or len(np.unique(indices)) != len(indices)
            or coefs.shape != indices.shape or not np.isfinite(np.r_[raw, scale, mean, coefs, intercept]).all()):
        raise ValueError('Invalid model parameters')
    value = intercept + ((raw-mean)/scale)[indices] @ coefs
    if not np.isfinite(value):
        raise ValueError('Nonfinite prediction')
    return value
