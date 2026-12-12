"""Offline tests for the optional public historical experiment."""
from datetime import timedelta
import io
import json
import unittest
from tools import moex_study as m


def response(rows):
    return io.BytesIO(json.dumps({'candles': {'columns': m.FIELDS, 'data': rows}}).encode())


class HistoricalStudy(unittest.TestCase):
    def test_pages_and_input_stream(self):
        days = [m.FIRST+timedelta(days=i) for i in range((m.LAST-m.FIRST).days+1)]
        candles = [[str(day), 101, 102, 99, 100, 42] for day in days if day.isoweekday() <= 5]
        offsets = []

        def get(url, timeout):
            self.assertTrue(url.startswith(m.ISS+'SBER/candles.json?'))
            self.assertNotIn('token', url)
            offset = int(url.split('start=')[1].split('&')[0])
            offsets.append(offset)
            return response(candles[offset:offset+500])

        rows = m.load('SBER', get)
        self.assertEqual(offsets, [0, 500, 1000, len(candles)])
        contents = m.experiment('SBER', rows).decode()
        self.assertEqual(contents.splitlines()[1], f'SBER {len(candles)} {len(candles)*4//5} 5')
        self.assertEqual(len(contents.splitlines()), len(candles)+3)

    def test_invalid_pages(self):
        good = ['2020-01-03', 101, 102, 99, 100, 42]
        for rows in ([], [good, good], [good[:1]+[0, 2, 1, 1, 1]],
                     [good[:1]+[1, 2, 1, float('nan'), 1]], [[None]*6]):
            with self.assertRaises((ValueError, AttributeError)):
                m.load('SBER', lambda *a, **k: response(rows))
        with self.assertRaises(ValueError):
            m.load('../private')
