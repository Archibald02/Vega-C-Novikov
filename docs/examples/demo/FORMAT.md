# Входной файл QPL-SMA-1

`docs/examples/demo/example.sma` начинается строкой `QPL-SMA-1`. Вторая строка задаёт символ, количество свечей, размер обучающей части и разрыв в свечах. Третья задаёт капитал, ставку комиссии в долях, фиксированный сбор, спред и проскальзывание в базисных пунктах, долю капитала, лот и шаг цены. Дальше идёт по строке на свечу. Поля разделены пробелами и идут в порядке `начало_UTC_мс конец_UTC_мс open high low close volume смещение_UTC_сек`. Профиль применяет обычные условия пересечения SMA и закрытие позиции по завершении опыта.

```bash
python docs/examples/demo/export_cli_input.py > docs/examples/demo/example.sma
./build-cli/quant_holdout < docs/examples/demo/example.sma
```

Для файла из комплекта команда выводит:

```text
Dataset: DEMO
Final period UTC: [2025-06-29T21:00:00Z, 2025-11-03T21:00:00Z)
Candles: 91
Model | Net return (%) | Max drawdown (%)
SMA 5/20 | -6.6665351450 | 9.8949746597
Buy and hold | -9.4154205600 | 20.1357412971
```
