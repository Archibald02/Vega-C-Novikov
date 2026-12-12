# Как проверить 19 требований Quant Price Live

На защите можно выбрать строку, открыть исходник и показать независимую проверку. Для шагов интерфейса начните с **Начать с ДЕМО**. Имена тестов ниже даны по первым словам сценария doctest. Все файлы открываются в текущей ветке.

| № | Что проверить | Код | Тест | Ожидаемый результат |
|---:|---|---|---|---|
| 3 | Согласование времени | [aligned_correlation](../src/research.cpp) | [Correlations align / Session limits](../tests/test_research.cpp) | Концы каждого интервала совпадают, дата сессии учитывает смещение UTC |
| 4 | Ошибки, пропуски и возраст | [Загрузка](../app/market_history.cpp), [счётчики](../app/main_window.cpp) | [Restart ignores stale replies](../tests/test_network.cpp) | После отмены старая страница не заменяет данные. В «Качестве» видны пропуски и отклонения |
| 9 | Свечные индикаторы | [CandleFeatures](../src/research.cpp) | [Candle indicators](../tests/test_research.cpp) | Прогрев идёт по закрытиям отдельно от LAST |
| 10 | Диапазон и волатильность | [CandleFeatures](../src/research.cpp) | [Candle indicators](../tests/test_research.cpp) | Учитывается гэп, NATR равен 100 × ATR / Close |
| 21 | Распределение доходностей | [distribution](../src/research.cpp) | [Distribution quantiles](../tests/test_research.cpp) | Число наблюдений в столбцах гистограммы равно числу доходностей |
| 23 | Корреляции | [aligned_correlation](../src/research.cpp) | [Correlations align](../tests/test_research.cpp) | Двухдневное изменение не смешивается с однодневным |
| 24 | Лаговая зависимость | [acf, pacf](../src/research.cpp) | [ADF KPSS ACF PACF](../tests/test_research.cpp) | Значения совпадают с независимым эталоном statsmodels |
| 25 | Стационарность | [stationarity](../src/research.cpp) | [ADF KPSS ACF PACF](../tests/test_research.cpp) | Статистики сверяются с эталоном. Нулевые гипотезы различаются |
| 28 | Стандартизация | [CandleFeatures](../src/research.cpp) | [Candle indicators](../tests/test_research.cpp) | При нулевой дисперсии Z-score недоступен |
| 39 | Вложенные правила | [compile_rule_expression](../src/research.cpp) | [All 40 four-leaf](../tests/test_rule_expressions.cpp) | Скобки и выключенные условия дают ожидаемую таблицу истинности |
| 47 | Последовательность | [PaperEngine](../src/research.cpp) | [Close signal](../tests/test_research.cpp) | Изменение будущих свечей сохраняет капитал прошлого |
| 48 | Издержки | [entry, exit](../src/research.cpp) | [Cash funded fills](../tests/test_research.cpp) | Денежный остаток совпадает с ручным расчётом |
| 49 | Стоп и цель | [step](../src/research.cpp) | [Both stop target](../tests/test_research.cpp) | Очерёдность касаний меняет исход. Гэп учитывается по открытию |
| 50 | Последовательные окна | [walk_forward](../src/research.cpp) | [Walk forward](../tests/test_research.cpp) | Будущее окно не участвует в выборе параметров |
| 55 | Отчёт | [result](../src/research.cpp) | [Metric definitions](../tests/test_research.cpp), [CLI](../tests/check_holdout_cli.py) | При нулевой вариации отношение к ней недоступно. CLI повторяет итоговую таблицу |
| 56 | Единая база сравнения | [final_holdout](../src/robustness.cpp) | [Final strategy](../tests/test_research.cpp) | Обе модели начинают с одинаковыми деньгами и оцениваются на одних датах |
| 73 | Виртуальный счёт | [PaperEngine](../src/research.cpp) | [Paper replay](../tests/test_research.cpp) | Пошаговый и пакетный расчёты согласованы |
| 76 | Журнал и трассировка | [trace_fill](../src/research.cpp) | [Execution trace](../tests/test_execution_timing.cpp) | По журналу восстанавливаются цена, объём, комиссия и остаток |
| 78 | Остановка | [request_stop](../src/research.cpp) | [Risk halt](../tests/test_research.cpp) | Новые входы запрещены, закрытие ждёт доступное открытие |

[Маршрут защиты](defense.md) · [Схемы UML](uml.md) · [Команды сборки](../README.md)
