# Архитектура Quant Price Live

![Консоль читает QPL-SMA-1, Qt читает рыночные и локальные данные. Оба приложения используют численное ядро C++17](../media/architecture.png)

У консоли и Qt свои форматы ввода и вывода. Финальный расчёт выполняет одна функция `quant::final_holdout`. [Архитектурное решение](adr-cli.md) · [Диаграммы UML](uml.md)

| Модуль | Ответственность | Точки входа в код |
| --- | --- | --- |
| Приложение и навигация | Запуск Qt, выбор рабочего места, показ состояния и действий пользователя. | [`app/main.cpp`](https://github.com/Archibald02/Vega-C-Novikov/blob/main/app/main.cpp) · [`workspace_navigation.cpp`](https://github.com/Archibald02/Vega-C-Novikov/blob/main/app/workspace_navigation.cpp) |
| Источники и транспорт | Раздельное получение снимков LAST и истории OHLCV, разбор ответов, тайм-ауты и отмена запросов. | [`market_feed.cpp`](https://github.com/Archibald02/Vega-C-Novikov/blob/main/app/market_feed.cpp) · [`market_history.cpp`](https://github.com/Archibald02/Vega-C-Novikov/blob/main/app/market_history.cpp) · [`json_http.cpp`](https://github.com/Archibald02/Vega-C-Novikov/blob/main/app/json_http.cpp) |
| Контроль качества и история | Проверка и согласование свечей, календарная сверка, ограниченный каталог в RAM и необязательный дисковый кэш. | [`history_manager.cpp`](https://github.com/Archibald02/Vega-C-Novikov/blob/main/app/history_manager.cpp) · [`history_calendar.cpp`](https://github.com/Archibald02/Vega-C-Novikov/blob/main/app/history_calendar.cpp) · [`history_disk_cache.cpp`](https://github.com/Archibald02/Vega-C-Novikov/blob/main/app/history_disk_cache.cpp) |
| Численное ядро | Расчёты C++17 без зависимости от Qt. Индикаторы, статистика, бэктест, устойчивость и портфель. | [`include/quant/`](https://github.com/Archibald02/Vega-C-Novikov/tree/main/include/quant) · [`src/`](https://github.com/Archibald02/Vega-C-Novikov/tree/main/src) |
| Консоль | Читает свечи и параметры опыта из файла или stdin, выводит сравнение моделей в stdout. | [`cli/holdout.cpp`](../../cli/holdout.cpp) |
| Исследование и виртуальный счёт | Передача настроек в движок, фоновые расчёты, графики, журнал решений и контроль риска. | [`research_panel.cpp`](https://github.com/Archibald02/Vega-C-Novikov/blob/main/app/research_panel.cpp) · [`research_workbench.cpp`](https://github.com/Archibald02/Vega-C-Novikov/blob/main/app/research_workbench.cpp) · [`portfolio_panel.cpp`](https://github.com/Archibald02/Vega-C-Novikov/blob/main/app/portfolio_panel.cpp) |
| Экспорт и повторение | Локальные проекты, отчёты и проверяемые снимки с параметрами и эталонными результатами. | [`research_snapshot.cpp`](https://github.com/Archibald02/Vega-C-Novikov/blob/main/app/research_snapshot.cpp) · [`research_experiments.cpp`](https://github.com/Archibald02/Vega-C-Novikov/blob/main/app/research_experiments.cpp) |

### Поток данных

Котировки LAST попадают в скользящее окно. Закрытые свечи идут в рабочий набор исследования, из которого фоновая задача строит индикаторы и рассчитывает результаты стратегии. Виртуальный счёт принимает свечи по одной и обновляет деньги, позицию и журнал. [Ход расчёта](pipeline.md)

### Расширяемость

Новые показатели можно добавлять в численное ядро с автономными эталонами. Для нового источника данных потребуются адаптер к существующим моделям, правила времени и качества, тестовые ответы и проверка асинхронного подключения. Запланированные работы описаны в [плане развития](ROADMAP_RU.md).
