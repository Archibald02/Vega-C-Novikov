"""Local aggregate research documents. No external resources, no raw candles."""
from hashlib import sha256
from html import escape
from pathlib import Path
import json
from zipfile import ZipFile, ZIP_DEFLATED

import matplotlib
matplotlib.use('Agg')
from matplotlib import pyplot as plt
from docx import Document
from docx.shared import Inches
from openpyxl import Workbook
from openpyxl.styles import Font, PatternFill
from pptx import Presentation
from pptx.util import Inches as SlideInches


def rows(summary):
    yield ['Модель', 'MAE', 'RMSE', 'p DM/HAC', 'MAE тест − обучение']
    for name, m in summary['models']['metrics'].items():
        yield [name, m['mae'], m['rmse'], (m['dm_hac'] or {}).get('p'), m.get('test_minus_train_mae')]


def formatted(row):
    return ['—' if value is None else f'{value:.5f}' if isinstance(value, float) else str(value) for value in row]


def describe(data):
    models = data['models']
    base = models['metrics']['Zero']['mae']
    ridge = models['metrics']['SelectedRidge']['mae']
    issue = len(models['issues'])
    return [
        f"{data['source']} · {', '.join(data['symbols'])} · {data['start']} — {data['end']}",
        f"Обучение {models['train']} · разрыв {models['gap']} · тест {models['test']}. "
        "Цель — следующая логарифмическая доходность в процентных пунктах.",
        f"MAE линейной модели с подбором {ridge:.5f}. У нулевого прогноза {base:.5f}. "
        + ("На этом участке ошибка снизилась." if ridge < base else "На этом участке улучшения нет."),
        f"Пересмотр набора моделей после проверки нарушает независимость теста. "
        f"Недоступных расчётов — {issue}. Диагностика и предупреждения записаны в result.json.",
        "Приведены исследовательские оценки. Прогноз и эффект после торговых издержек — разные задачи. "
        "Значения p описательные, поправка на множественные проверки не применялась.",
        "MAE = среднее |y − прогноз|. RMSE = корень из средней квадратичной ошибки. "
        "DM сравнивает квадраты ошибок с нулевым прогнозом, использует HAC с четырьмя лагами.",
        "Источники и методы · https://github.com/Archibald02/Vega-C-Novikov/blob/main/docs/science.md",
    ]


def charts(data, folder):
    labels = list(data['models']['metrics'])
    errors = [data['models']['metrics'][key]['mae'] for key in labels]
    fig, ax = plt.subplots(figsize=(8, 5.5))
    ax.barh(labels, errors, color=['#157365' if x < errors[0] else '#385571' for x in errors])
    ax.axvline(errors[0], color='#e5904a', lw=1.5, ls='--')
    ax.invert_yaxis()
    ax.set_title('Средняя абсолютная ошибка на проверке', loc='left')
    ax.set_xlabel('Процентные пункты на интервал')
    fig.tight_layout()
    fig.savefig(folder/'errors.png', dpi=145)
    plt.close(fig)
    fig, ax = plt.subplots(figsize=(8, 4))
    portfolios = data['portfolios']
    left = [0.]*len(portfolios)
    for i, symbol in enumerate(data['symbols']):
        w = [s['weights'][i] for s in portfolios.values()]
        ax.barh(list(portfolios), w, left=left, label=symbol, color=['#235977', '#238776', '#e6ac56'][i])
        left = [a+b for a, b in zip(left, w)]
    ax.set_title('Начальные веса по обучающей выборке', loc='left')
    ax.legend(loc='upper center', bbox_to_anchor=(.5, -.1), ncol=3)
    fig.tight_layout()
    fig.savefig(folder/'weights.png', dpi=145)
    plt.close(fig)
    with ZipFile(folder/'figures.zip', 'w', ZIP_DEFLATED) as archive:
        for filename in ['errors.png', 'weights.png']:
            archive.write(folder/filename, filename)


def export(data, output):
    folder = Path(output)
    folder.mkdir(exist_ok=False, parents=True)
    title = 'Quant Price Live · лаборатория'
    lines = describe(data)
    records = list(rows(data))
    table = [formatted(r) for r in records]
    charts(data, folder)
    (folder/'result.json').write_text(json.dumps(data, indent=2, ensure_ascii=False, allow_nan=False), encoding='utf-8')
    doc = Document()
    doc.core_properties.author = 'Quant Price Live'
    doc.add_heading(title, 0)
    for line in lines[:4]:
        doc.add_paragraph(line)
    frame = doc.add_table(rows=0, cols=len(table[0]))
    frame.style = 'Table Grid'
    for row in table:
        for value, dst in zip(row, frame.add_row().cells):
            dst.text = value
    doc.add_page_break()
    doc.add_heading('Результаты и ограничения', 1)
    for chart in ['errors.png', 'weights.png']:
        doc.add_picture(str(folder/chart), width=Inches(5.5))
    for line in lines[4:]:
        doc.add_paragraph(line)
    doc.save(folder/'report.docx')

    workbook = Workbook()
    sheet = workbook.active
    sheet.title = 'Прогнозы'
    for row in records:
        sheet.append(row)
    sheet.auto_filter.ref = sheet.dimensions
    portfolio = workbook.create_sheet('Портфели')
    portfolio.append(['Метод', *data['symbols'], 'Сумма весов', 'Концентрация', 'Итог, доля', 'Шок, доля'])
    for j, (name, values) in enumerate(data['portfolios'].items(), start=2):
        portfolio.append([name, *values['weights'], f'=SUM(B{j}:D{j})', values['hhi'],
                          values['fixed']['net'], values['shock']])
    for tab in workbook:
        tab.freeze_panes = 'B2'
        for col in tab[1]:
            col.font = Font(color='FFFFFF', bold=True)
            col.fill = PatternFill('solid', fgColor='185F59')
            tab.column_dimensions[col.column_letter].width = 24
        for cells in tab.iter_rows(min_row=2, min_col=2):
            for cell in cells:
                cell.number_format = '0.00000'
    methods = workbook.create_sheet('Методика')
    methods.column_dimensions['A'].width = 145
    for line in lines:
        methods.append([line])
    workbook.save(folder/'tables.xlsx')

    presentation = Presentation()
    presentation.core_properties.author = 'Quant Price Live'
    for heading, body, picture in [(title, lines[:2], None), ('Прогнозы', [], 'errors.png'),
                                    ('Распределение капитала', [], 'weights.png'),
                                    ('Что проверить', lines[2:5], None)]:
        slide = presentation.slides.add_slide(presentation.slide_layouts[5 if picture else 1])
        slide.shapes.title.text = heading
        if picture:
            slide.shapes.add_picture(str(folder/picture), SlideInches(1), SlideInches(1.5), width=SlideInches(8))
        else:
            slide.placeholders[1].text = '\n\n'.join(body)
    presentation.save(folder/'defense.pptx')
    tex = [r'\documentclass{article}',r'\usepackage{fontspec}',r'\setmainfont{DejaVu Serif}',
           r'\usepackage{graphicx}',r'\usepackage[a4paper,margin=23mm]{geometry}',r'\begin{document}',r'\sloppy',r'\section*{Quant Price Live}']
    tex.extend(line.replace('%',r'\%')+r'\par' for line in lines[:-1])
    tex.append(r'\medskip\noindent\resizebox{\linewidth}{!}{\begin{tabular}{lrrrr}')
    for row in table:
        tex.append(' & '.join(row)+r'\\')
    tex.extend([r'\end{tabular}}\clearpage',r'\noindent\includegraphics[width=\linewidth]{errors.png}\par',
                r'\noindent\includegraphics[width=\linewidth]{weights.png}',r'\end{document}'])
    (folder/'report.tex').write_text('\n'.join(tex),encoding='utf-8')
    html = ["<!doctype html><html lang='ru'><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>",
            f"<title>{title}</title><style>body{{font:17px/1.5 system-ui;color:#20364d;max-width:920px;margin:auto;padding:20px}}",
            "th,td{padding:.4em;text-align:right}tr:nth-child(odd){background:#eef6f5}img{max-width:100%}h1,h2{color:#14695d}div{overflow:auto}</style>",
            f'<h1>{title}</h1>', *(f'<p>{escape(x)}</p>' for x in lines[:4]), '<div><table>']
    for i, row in enumerate(table):
        tag = 'th' if i == 0 else 'td'
        html.append('<tr>'+''.join(f'<{tag}>{escape(v)}</{tag}>' for v in row)+'</tr>')
    html.extend(['</table></div><img src="errors.png" alt="MAE"><img src="weights.png" alt="Веса">',
                 '<h2>Ограничения и методы</h2>', *(f'<p>{escape(x)}</p>' for x in lines[4:]), '</html>'])
    (folder/'report.html').write_text(''.join(html), encoding='utf-8')
    files = sorted(folder.iterdir())
    (folder/'SHA256SUMS.txt').write_text(''.join(f'{sha256(p.read_bytes()).hexdigest()}  {p.name}\n' for p in files),encoding='utf-8')
