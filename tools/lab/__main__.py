"""Run from repository root with python -m tools.lab."""
import os
for variable in ('OPENBLAS_NUM_THREADS', 'MKL_NUM_THREADS', 'OMP_NUM_THREADS', 'NUMEXPR_NUM_THREADS'):
    os.environ[variable] = '1'

import argparse
from hashlib import sha256
import importlib.metadata as metadata
import json
import sys
import warnings
import numpy as np

from . import data, models, portfolio, strategies


def clean(value):
    if isinstance(value, np.ndarray):
        return clean(value.tolist())
    if isinstance(value, (list, tuple)):
        return [clean(x) for x in value]
    if isinstance(value, dict):
        return {k: clean(v) for k, v in value.items()}
    if isinstance(value, np.generic):
        return clean(value.item())
    if isinstance(value, float) and not np.isfinite(value):
        return None
    return value


def run(official=False, full=True, cap=1., view=.0003, shock=(-.10, -.15, -.20), groups=('A', 'B', 'C')):
    if (not np.isfinite(view) or abs(view)>1 or len(shock)!=3 or len(groups)!=3
            or not all(-1 <= x <= 10 for x in shock) or not all(str(x).isalnum() and len(str(x))<=8 for x in groups)):
        raise ValueError('Invalid scenario')
    prices, info = data.official() if official else data.demo()
    days = info.pop('dates')
    with warnings.catch_warnings(record=True) as observed:
        warnings.simplefilter('always')
        result = models.evaluate(prices, full)
        cut = 20+result['train']
        if full and not official:
            # A separately labelled intraday simulation. Never decompose official daily data this way.
            daily = np.diff(np.log(prices[:, 0])) * 100
            noise = np.random.default_rng(214).normal(0., .25, (len(daily), 12))
            intraday = noise - noise.mean(axis=1, keepdims=True) + daily[:, None]/12
            result['HAR_RV_synthetic_12'] = models.har_rv(intraday, cut)
        weights = portfolio.experiment(prices, cut, groups, cap, view, np.array(shock))
        scores = strategies.study(prices[:, 0], cut)
    return clean({'schema': 'qpl.lab.1', **info, 'start': days[0], 'end': days[-1], 'train_end': days[cut],
                  'first_test_return_end': days[cut+2],
                  'data_sha256': sha256(prices.astype('<f8').tobytes()+'|'.join(days).encode()).hexdigest(),
                  'settings': {'full': full, 'group_cap': cap, 'group_ids': groups, 'view': view, 'shock': shock},
                  'versions': {k: metadata.version(k) for k in ('numpy','scipy','statsmodels','scikit-learn','arch')},
                  'models': result, 'portfolios': weights, 'strategies': scores,
                  'warnings': sorted({w.category.__name__ for w in observed})})


def main():
    parser = argparse.ArgumentParser(description='Локальный практикум. По умолчанию синтетическое ДЕМО.')
    parser.add_argument('--moex',action='store_true',help='Запросить официальную историю без подмены ДЕМО')
    parser.add_argument('--quick',action='store_true',help='Пропустить тяжёлую эконометрику')
    parser.add_argument('--groups',nargs=3,default=['A','B','C'],help='Три кода групп, без персональных данных')
    parser.add_argument('--cap',type=float,default=1.,help='Лимит на группу, доля')
    parser.add_argument('--view',type=float,default=.0003,help='Ожидаемая разница доходностей первой и второй бумаг, доля за шаг')
    parser.add_argument('--shock',type=float,nargs=3,default=[-.10,-.15,-.20],help='Три условных изменения в долях')
    parser.add_argument('--output',help='Создать новый каталог со сводными документами')
    args = parser.parse_args()
    try:
        result = run(args.moex,not args.quick,args.cap,args.view,args.shock,args.groups)
        print(json.dumps(result,ensure_ascii=False,indent=2,allow_nan=False))
        if args.output:
            from .report import export
            export(result,args.output)
    except (ValueError, RuntimeError, OSError, KeyError, AttributeError, ArithmeticError, TypeError,
            IndexError, np.linalg.LinAlgError) as error:
        print('Опыт прерван. Проверьте источник, параметры и новый путь вывода.',type(error).__name__,file=sys.stderr)
        return 1
    return 0


if __name__=='__main__':
    sys.exit(main())
