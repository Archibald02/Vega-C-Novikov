# Quant Price Live

Quant Price Live — учебное приложение на C++17 и Qt 6 для анализа котировок российских акций и проверки торговых правил на истории. В примере из комплекта сравниваются пересечение скользящих средних и покупка с удержанием. Пример работает без сети.

[Запуск на Windows](#windows) · [Сборка консоли](#console) · [Результаты DEMO](#demo-results) · [Документация](#functional-requirements)

<a name="windows"></a>

## Запуск на Windows

Скачайте `QuantPriceLive-6.18.2-Windows-x64.zip`. Опубликованные архивы находятся в Releases, архив проверяемой ветки — в разделе **Artifacts** её сборки. Для скачивания из Actions войдите в GitHub. Распакуйте архив целиком и запустите `quant_price_live.exe` или `START_QUANT_PRICE_LIVE.cmd`. Пакет рассчитан на Windows 10/11 x64 и включает библиотеки Qt и Visual C++. Версия и коммит записаны в `VERSION.json`. [Выпуски](https://github.com/Archibald02/Vega-C-Novikov/releases) · [Сборки GitHub Actions](https://github.com/Archibald02/Vega-C-Novikov/actions/workflows/ci.yml)

В меню **Исследование → Проект и отчёт → Открыть проект…** выберите `docs/examples/demo/example.qpl.json`. В разделе **Устойчивость** нажмите **Открыть отложенные 20% истории**. Просмотр помечается как повторный, поскольку выборку уже открывали для отчёта. Чтобы повторить сохранённый расчёт, откройте `example.qps.json` из той же папки через **Проект и отчёт → Повторить проверки снимка…**.

Для запуска из PowerShell перейдите в распакованную папку и выполните команду.

```powershell
.\quant_holdout.exe docs/examples/demo/example.sma
```

[Офлайн-инструкция для Windows](docs/guides/START_HERE.html) · [Отчёт в браузере](docs/examples/demo/report.html)

<a name="console"></a>

## Сборка консоли

Из корня репозитория выполните команды ниже. Достаточно CMake 3.20+ и компилятора C++17. Qt, дисплей и подключение к сети для этой сборки не нужны.

```bash
cmake -S . -B build-cli -DCMAKE_BUILD_TYPE=Release -DBUILD_GUI=OFF -DBUILD_TESTING=OFF -DBUILD_BENCHMARKS=OFF
cmake --build build-cli --config Release --target quant_holdout
./build-cli/quant_holdout docs/examples/demo/example.sma
```

С генератором Visual Studio исполняемый файл находится в `build-cli/Release/quant_holdout.exe`. Без аргумента программа читает стандартный ввод. При ошибке она печатает причину в stderr и завершается с ненулевым кодом. [Формат входного файла](docs/examples/demo/FORMAT.md)

<a name="demo-results"></a>

## Результаты DEMO

Из 480 синтетических дневных свечей первые 384 использованы для выбора окон SMA. После разрыва в пять свечей осталось 91 наблюдение с 30 июня по 3 ноября 2025 года по московскому времени. Каждая модель начала этот период со 100 000 ₽.

| Модель | Чистая доходность | Максимальная просадка |
| --- | ---: | ---: |
| Пересечение SMA 5/20 | −6,6665% | 9,8950% |
| Купить и держать | −9,4154% | 20,1357% |

Обе модели получили убыток. У SMA просадка на этой траектории была меньше. [Условия эксперимента и разбор сделки](docs/examples/demo/REPORT_RU.md) · [График и контрольные значения](docs/development/research.md)

## Сборка GUI и проверки

Для GUI нужен Qt 6.5+ с модулями Widgets, Network, WebSockets и Concurrent. Для тестов нужен Python 3. Тесты сетевого слоя используют localhost. Подставьте путь к своему Qt.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/path/to/qt
cmake --build build --config Release --parallel 2
ctest --test-dir build -C Release --output-on-failure
```

[Настройка на Windows и Linux](docs/reference/project-reference.md#сборка-из-исходников) · [Автоматические проверки и бенчмарки](docs/development/research.md)

<a name="architecture"></a>

## Архитектура

Численное ядро `quant` обрабатывает свечи, моделирует исполнение и считает метрики. Qt-приложение получает рыночные или локальные данные и формирует отчёты. Консоль читает свечи и параметры, затем вызывает ту же функцию `quant::final_holdout`.

![Общее численное ядро для Qt и консоли](docs/media/architecture.png)

[Модули и поток данных](docs/development/architecture.md) · [Диаграммы UML](docs/development/uml.md) · [Причины выбора консольного запуска](docs/development/adr-cli.md)

<a name="functional-requirements"></a>

## Документация

| Материал | Содержание |
| --- | --- |
| [Руководство пользователя](docs/guides/WORKBENCH_GUIDE_RU.md) | Котировки MOEX ISS, настройка правил, исследование, виртуальный счёт и портфель |
| [Требования и приёмка](docs/development/requirements.md) | Функции проекта, измеримые критерии и ссылки на реализацию и тесты |
| [Формулы и допущения](docs/reference/theory.md) | Индикаторы, статистика, условия исполнения и ограничения |
| [История версий](docs/releases/CHANGELOG.md) | Изменения по выпускам |

<a href="LICENSE">Лицензия</a> · [Сторонние компоненты](docs/reference/THIRD_PARTY.md) · [Хранение данных](docs/reference/PRIVACY.md) · [Doxygen](https://archibald02.github.io/Vega-C-Novikov/)
