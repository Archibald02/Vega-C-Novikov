"""Compare locally chosen aggregate summaries. Never load pickled estimators."""
from pathlib import Path
from html import escape
import argparse
import json
import math


def compare(folders, output):
    if not 1 <= len(folders) <= 20:
        raise ValueError('Choose 1..20 experiment directories')
    rows = []
    for index, directory in enumerate(folders, 1):
        file = Path(directory)/'result.json'
        if file.is_symlink() or not file.is_file() or file.stat().st_size > 512*1024:
            raise ValueError('Invalid report file')
        with file.open('rb') as handle:
            data = json.loads(handle.read(512*1024+1))
        if data['schema'] != 'qpl.lab.1':
            raise ValueError('Wrong report schema')
        metrics = data['models']['metrics']
        if not isinstance(metrics, dict) or not 1 <= len(metrics) <= 64:
            raise ValueError('Invalid comparison')
        for name, score in metrics.items():
            values = [score[k] for k in ('mae', 'rmse')]
            if not all(type(x) in (float,int) and math.isfinite(x) and x >= 0 for x in values):
                raise ValueError('Invalid score')
            fields = [str(index), str(data['source'])[:100], str(data['data_sha256'])[:16],
                      str(data['train_end'])[:10], str(data['first_test_return_end'])[:10],
                      name[:32], *[f'{v:.6f}' for v in values]]
            rows.append('<tr>'+''.join(f'<td>{escape(field)}</td>' for field in fields)+'</tr>')
    with Path(output).open('x',encoding='utf-8') as page:
        page.write('<!doctype html><html lang="ru"><meta charset="utf-8"><title>Сравнение опытов</title>'
                   '<style>body{font:16px system-ui;margin:3%;color:#183454}td,th{padding:6px}'
                   'tr:nth-child(odd){background:#e1f4ee}</style><h1>Сравнение опытов</h1>'
                   '<p>Сравнивайте ошибки только при одинаковых данных, задаче и датах разделения.</p>'
                   '<table><tr><th>№</th><th>Источник</th><th>Хэш данных</th><th>Обучение до</th>'
                   '<th>Первая цель</th><th>Модель</th><th>MAE</th><th>RMSE</th></tr>')
        page.write(''.join(rows)+'</table></html>')
    return len(folders)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description='Сравнение до 20 локальных опытов Quant Price Live')
    parser.add_argument('folders',nargs='+',type=Path)
    parser.add_argument('--output',type=Path,required=True)
    args = parser.parse_args()
    try:
        print('Обработано опытов',compare(args.folders, args.output))
    except (OSError, KeyError, ArithmeticError, TypeError, ValueError, RecursionError) as error:
        parser.error('Не удалось прочитать сводки или создать новый файл (' + type(error).__name__ + ')')
