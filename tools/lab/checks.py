"""Offline invariants for the optional research environment."""
import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from .__main__ import run
from . import models, data, portfolio, strategies, report
import numpy as np
from docx import Document
from openpyxl import load_workbook
from pptx import Presentation


class LabTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.result = run()
        cls.prices, cls.info = data.demo()

    def test_complete_demo(self):
        payload = self.result
        self.assertEqual(payload['models']['issues'], [])
        self.assertEqual(len(payload['models']['metrics']), 16)
        self.assertEqual(len(payload['portfolios']), 5)
        self.assertEqual(len(payload['models']['econometrics']), 8)
        x, y, cut = models.design(self.prices)
        self.assertEqual(len(x), 459)
        self.assertAlmostEqual(payload['models']['metrics']['Zero']['mae'], np.mean(np.abs(y[cut+1:])))
        self.assertEqual(payload['models']['metrics']['PreviousReturn']['first_forecast'], y[cut])
        self.assertNotIn('prices', json.dumps(payload))
        self.assertNotIn('dates', json.dumps(payload))

    def test_future_cannot_change_first_forecast_or_choice(self):
        x, _, cut = models.design(self.prices)
        changed = self.prices.copy()
        changed[cut+22:] *= np.array([1.08, .93, 1.04])
        np.testing.assert_equal(models.design(changed)[0][:cut+2], x[:cut+2])
        with patch.object(data, 'demo', return_value=(changed, self.info.copy())):
            alt = run()
        for key in ['search', 'selected_features', 'econometrics']:
            self.assertEqual(alt['models'][key], self.result['models'][key])
        for name, original in self.result['models']['metrics'].items():
            self.assertAlmostEqual(original['first_forecast'], alt['models']['metrics'][name]['first_forecast'])
        for name, model in self.result['portfolios'].items():
            np.testing.assert_allclose(model['weights'], alt['portfolios'][name]['weights'], atol=1e-10)
        for name in ['genetic', 'bayes']:
            self.assertEqual(alt['strategies'][name]['periods'], self.result['strategies'][name]['periods'])
        self.assertNotEqual(alt['models']['metrics']['Zero']['mae'], self.result['models']['metrics']['Zero']['mae'])

    def test_realized_variance_and_purging(self):
        sample = np.random.default_rng(97).normal(size=(100, 12))
        before = models.har_rv(sample, 80)
        sample[80:] *= 3
        after = models.har_rv(sample, 80)
        self.assertEqual(before['first_prediction'], after['first_prediction'])
        self.assertNotEqual(before['mae'], after['mae'])
        self.assertEqual(before['test_days'], 20)
        for left, right in models.purged_splits(500, horizon=7, embargo=3):
            self.assertLessEqual(left[-1]+7+3, right[0])
        self.assertRaises(ValueError, models.purged_splits, 100, 70)
        self.assertRaises(ValueError, models.har_rv, np.ones((120, 12)), 80)

    def test_fail_closed_and_bounds(self):
        with patch.object(data, 'official', side_effect=OSError), patch.object(data, 'demo') as demo:
            self.assertRaises(OSError, run, True)
            demo.assert_not_called()
        for values in (np.ones((200, 3)), np.zeros((100, 3)), np.full((201, 3), np.nan),
                       np.ones((1501, 3)), np.ones((301, 1))):
            self.assertRaises(ValueError, models.design, values)
        self.assertRaises(ValueError, run, shock=[-1.1, .2, .1])
        self.assertRaises(ValueError, portfolio.budget, [.1, .9], ['g', 'g'], .75)

    def test_portfolio_constraints_and_risk(self):
        summaries = portfolio.experiment(self.prices, 385, ['x', 'y', 'y'], .6, .0003, np.full(3,-.1))
        for row in summaries.values():
            w = row['weights']
            self.assertAlmostEqual(w.sum(), 1)
            self.assertGreaterEqual(w.min(), -1e-9)
            self.assertLessEqual(max(w[0], w[1]+w[2]), .6000001)
            self.assertAlmostEqual(row['risk_contributions'].sum(), 1)
            self.assertAlmostEqual(row['shock'], -.1)
        # A zero-return instrument strictly dominates constant negative returns for both objectives.
        r = np.tile([0., -.01, -.03], (100, 1))
        for objective in ['CVaR', 'MaxDD']:
            solution = portfolio.minimum_returns_risk(r, objective, ['a','b','c'], 1.)
            np.testing.assert_allclose(solution, [1., 0., 0.], atol=1e-9)

    def test_latency_liquidity_and_price_limits(self):
        order = strategies.virtual_fill
        bar = [100., 104., 98., 101., 1000.]
        self.assertEqual(order(1,'limit',97,20,bar,1000)['quantity'], 0)
        self.assertEqual(order(-1,'limit',102,20,bar,1000,7)['quantity'], -3)
        self.assertLessEqual(order(1,'limit',99,100,bar,1000)['price'], 99)
        self.assertGreater(order(1,'stop',99,100,bar,1000)['price'], 100)
        self.assertEqual(order(1,'stop',99,100,bar,0)['quantity'], 0)
        self.assertRaises(ValueError, order, 1,'bad',90,10,bar,0)
        price = np.arange(1., 30.)
        returns, position = strategies.trades(price,3,6,positions=True)
        self.assertEqual(np.flatnonzero(position)[0], 6)
        other = price.copy()
        other[7] *= 3
        self.assertEqual(strategies.trades(other,3,6,positions=True)[1][6],position[6])
        self.assertNotEqual(strategies.trades(other,3,6)[6],returns[6])
        self.assertEqual(strategies.trades(price,3,6,skip=100).sum(), 0.)

    def test_portable_model_and_history(self):
        x, _, cut = models.design(self.prices)
        model = self.result['models']['linear_model']
        estimate = models.predict_ridge(model, x[cut+1])
        self.assertAlmostEqual(self.result['models']['metrics']['SelectedRidge']['first_forecast'], estimate)
        self.assertRaises(ValueError, models.predict_ridge, dict(model, indices=[0,0]), x[0])
        from .registry import compare
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)
            for i in range(2):
                (path/str(i)).mkdir()
                (path/str(i)/'result.json').write_text(json.dumps(self.result))
            self.assertEqual(compare([path/'0',path/'1'],path/'summary.html'), 2)
            self.assertIn('SelectedRidge',(path/'summary.html').read_text())
            self.assertRaises(FileExistsError,compare,[path/'0'],path/'summary.html')

    def test_documents_match_the_json(self):
        with tempfile.TemporaryDirectory() as temp:
            dest = Path(temp)/'demo'
            report.export(self.result, dest)
            self.assertRaises(FileExistsError, report.export, self.result, dest)
            for line in (dest/'SHA256SUMS.txt').read_text().splitlines():
                digest, filename = line.split('  ')
                self.assertEqual(hashlib.sha256((dest/filename).read_bytes()).hexdigest(), digest)
            reference = self.result['models']['metrics']['Zero']['mae']
            self.assertAlmostEqual(load_workbook(dest/'tables.xlsx')['Прогнозы']['B2'].value, reference)
            doc = Document(dest/'report.docx')
            self.assertEqual(doc.tables[0].cell(1,1).text, f'{reference:.5f}')
            self.assertEqual(len(Presentation(dest/'defense.pptx').slides), 4)
            self.assertIn(f'{reference:.5f}', (dest/'report.tex').read_text(encoding='utf-8'))
            self.assertNotIn('<script', (dest/'report.html').read_text(encoding='utf-8'))


if __name__ == '__main__':
    unittest.main()
