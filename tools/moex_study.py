"""Rebuild a fixed historical study from official MOEX ISS. Never write raw quotes to disk."""
import argparse
from datetime import date, datetime, time, timedelta, timezone
import hashlib
import json
import math
from pathlib import Path
import subprocess
import sys
from urllib.parse import urlencode
from urllib.request import build_opener, HTTPRedirectHandler

SYMBOLS = ('SBER', 'GAZP', 'LKOH')
FIRST, LAST = date(2020, 1, 1), date(2024, 12, 31)
MSK = timezone(timedelta(hours=3))
FIELDS = ('begin', 'open', 'high', 'low', 'close', 'volume')
ISS = 'https://iss.moex.com/iss/engines/stock/markets/shares/boards/TQBR/securities/'


class NoRedirect(HTTPRedirectHandler):
    def redirect_request(self, *args):
        return None


def load(symbol, get=build_opener(NoRedirect()).open):
    if symbol not in SYMBOLS:
        raise ValueError('Unsupported instrument')
    rows = []
    for _ in range(15):
        query = urlencode({'interval': 24, 'from': FIRST, 'till': LAST, 'start': len(rows),
                           'iss.meta': 'off', 'iss.only': 'candles', 'candles.columns': ','.join(FIELDS)})
        with get(ISS + symbol + '/candles.json?' + query, timeout=12) as response:
            body = response.read(1024 ** 2 + 1)
        if len(body) > 1024 ** 2:
            raise ValueError('Page overflow')
        block = json.loads(body)['candles']
        columns = block['columns']
        if len(columns) != len(FIELDS) or set(columns) != set(FIELDS):
            raise ValueError('Unexpected schema')
        if not block['data']:
            break
        for item in block['data']:
            if len(item) != len(columns) or len(rows) >= 1500:
                raise ValueError('Invalid response size')
            values = dict(zip(columns, item))
            day = date.fromisoformat(values['begin'].split(' ')[0])
            if not FIRST <= day <= LAST or (rows and rows[-1][0] >= day):
                raise ValueError('Duplicate or unordered date')
            prices = [values[k] for k in FIELDS[1:]]
            if not all(type(v) in (float, int) and math.isfinite(v) for v in prices):
                raise ValueError('Invalid price')
            o, h, low, c, volume = prices
            if not 0 < low <= min(o, c) <= max(o, c) <= h or volume < 0:
                raise ValueError('Invalid candle')
            rows.append((day, prices))
    else:
        raise ValueError('Page limit')
    if len(rows) < 1000 or (rows[0][0]-FIRST).days > 14 or (LAST-rows[-1][0]).days > 14:
        raise ValueError('Insufficient coverage')
    return rows


def experiment(symbol, rows):
    lines = ['QPL-SMA-1', f'{symbol} {len(rows)} {len(rows)*4//5} 5', '100000 0.0005 0 2 2 1 1 0']
    for day, values in rows:
        t = int(datetime.combine(day, time(), tzinfo=MSK).timestamp())*1000
        lines.append(' '.join(map(str, [t, t+86400000, *values, 10800])))
    return ('\n'.join(lines)+'\n').encode('ascii')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('program', type=Path)
    args = parser.parse_args()
    failed = False
    for ticker in SYMBOLS:
        try:
            data = load(ticker)
            request = experiment(ticker, data)
            result = subprocess.run([args.program.resolve(), '-'], input=request, check=True,
                                    capture_output=True, timeout=30)
            print(ticker, len(data), data[0][0], data[-1][0], hashlib.sha256(request).hexdigest())
            print(result.stdout.decode('ascii'))
        except (KeyError, IndexError, TypeError, ValueError, AttributeError, OSError, subprocess.SubprocessError) as error:
            failed = True
            print(ticker, 'unavailable', type(error).__name__, getattr(error, 'code', ''), file=sys.stderr)
    sys.exit(int(failed))
