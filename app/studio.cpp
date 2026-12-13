#include "research_panel.hpp"
#include "studio_data.hpp"
#include <QDialog>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QHeaderView>
#include <QMenu>
#include <QScrollArea>
#include <QSlider>
#include <QSplitter>
#include <QTimeZone>
#include <QtConcurrent>
#include <cmath>
#include <numeric>

namespace live {
namespace {
using namespace quant::study;
using namespace studio_data;
const QStringList pages = {
    "Обзор и качество", "Календарь",      "Сделки на свечах", "Сравнение", "Устойчивость",
    "Прогноз цены",     "Волатильность",  "Сценарии риска",   "Пары",      "Портфель",
    "Выплаты и сплиты", "Урок о будущем", "Словарь",          "Скринер",   "Разбор результата",
    "Сравнить шаблоны", "Риск и ориентир"};
const QColor teal("#4be0ba"), amber("#fac476"), red("#ff8893"), blue("#80b9ff");
QString number(double x, int digits = 3) {
    return std::isfinite(x) ? QString::number(x, 'f', digits) : QStringLiteral("—");
}
QString pct(double x) {
    return std::isfinite(x) ? number(x * 100, 2) + " %" : QStringLiteral("—");
}
QDate day(const quant::Bar &b) {
    return QDateTime::fromMSecsSinceEpoch(b.time, QTimeZone::fromSecondsAheadOfUtc(b.utc_offset_seconds))
        .date();
}
QString stamp(const quant::Bar &b) {
    return QDateTime::fromMSecsSinceEpoch(b.time, QTimeZone::fromSecondsAheadOfUtc(b.utc_offset_seconds))
        .toString("dd.MM.yyyy HH:mm");
}
QLabel *note(QVBoxLayout *l, const QString &text, bool heading = false) {
    auto *w = new QLabel(text);
    w->setWordWrap(true);
    w->setTextFormat(Qt::PlainText);
    w->setTextInteractionFlags(Qt::TextSelectableByMouse);
    if (heading)
        w->setProperty("studioHeading", true);
    l->addWidget(w);
    return w;
}
QTableWidget *table(QVBoxLayout *l, QStringList headers, int n) {
    auto *t = new QTableWidget(n, int(headers.size()));
    t->setHorizontalHeaderLabels(headers);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    t->horizontalHeader()->setMinimumSectionSize(76);
    t->horizontalHeader()->setSectionsMovable(true);
    t->verticalHeader()->setVisible(false);
    t->verticalHeader()->setDefaultSectionSize(31);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setMinimumHeight(52 + std::min(9, n) * 31);
    t->setMaximumHeight(t->minimumHeight() + 12);
    t->setAlternatingRowColors(true);
    l->addWidget(t);
    return t;
}
QTableWidgetItem *cell(QTableWidget *t, int row, int col, QString text, double heat = quant::unavailable()) {
    auto *item = new QTableWidgetItem(text);
    item->setToolTip(text);
    item->setTextAlignment(Qt::AlignCenter);
    if (std::isfinite(heat)) {
        const double amount = std::min(1., std::abs(heat) * 10);
        item->setBackground(heat < 0   ? QColor(77 + int(90 * amount), 43, 60)
                            : heat > 0 ? QColor(18, 73 + int(60 * amount), 69)
                                       : QColor("#2c4056"));
        item->setForeground(Qt::white);
    }
    t->setItem(row, col, item);
    return item;
}
void row(QTableWidget *t, int i, const QStringList &vals) {
    int j = 0;
    for (auto &v : vals)
        cell(t, i, j++, v);
}
PlotLine curve(const QString &name, QColor color, const Series &y, int first = 1) {
    PlotLine line{name, color, {}};
    const int size = int(y.size()), n = std::min(500, size);
    for (int j = 0; j < n; ++j) {
        const int i = n < 2 ? 0 : j * (size - 1) / (n - 1);
        line.points.append({double(first + i), y[i]});
    }
    return line;
}
VisualChart *chart(QVBoxLayout *l, const QString &title, const QString &description,
                   QVector<PlotLine> curves) {
    auto *w = new VisualChart;
    w->setMinimumHeight(284);
    w->set_lines(curves, title, description);
    l->addWidget(w, 1);
    return w;
}
void link(VisualChart *a, VisualChart *b) {
    for (auto pair : {std::make_pair(a, b), std::make_pair(b, a)}) {
        QObject::connect(pair.first, &VisualChart::cursor_changed, pair.second, &VisualChart::set_cursor);
        QObject::connect(pair.first, &VisualChart::range_changed, pair.second, &VisualChart::set_range);
    }
}
int absences(const History &b, const QMap<QDate, int> &calendar) {
    QSet<QDate> observed;
    for (const auto &bar : b)
        observed.insert(day(bar));
    int missing = 0;
    for (auto it = calendar.cbegin(); it != calendar.cend(); ++it)
        if (it.key() > day(b.front()) && it.key() < day(b.back()) && it.value() == 1 &&
            !observed.contains(it.key()))
            ++missing;
    return missing;
}
void overview(QVBoxLayout *l, Data d, Results r) {
    const auto &b = d->assets[0];
    note(l, QString("Как изменилась цена  ·  %1 — %2").arg(stamp(b.front()), stamp(b.back())), true);
    auto *t =
        table(l, {"Тикер", "Свечей", "За 1", "За 5", "За 20", "Последняя свеча"}, int(d->assets.size()));
    int i = 0;
    for (const auto &a : d->assets) {
        cell(t, i, 0, d->names[i]);
        cell(t, i, 1, QString::number(a.size()));
        int j = 2;
        for (std::size_t k : {1, 5, 20}) {
            const double ret =
                a.size() > k ? a.back().close / a[a.size() - 1 - k].close - 1 : quant::unavailable();
            cell(t, i, j++, pct(ret), ret);
        }
        cell(t, i++, 5, stamp(a.back()));
    }
    note(l, "Доходности по последним закрытым свечам каждого ряда. Проверьте крайние даты перед сравнением.");
    Series gap;
    int jumps = 0;
    for (std::size_t k = 1; k < b.size(); ++k) {
        gap.push_back(double(b[k].time - b[k - 1].end) / 3600000);
        if (gap.back() > 0)
            ++jumps;
    }
    auto *gaps =
        chart(l, "Паузы между свечами, ч", "Выходные и межсессионные паузы также попадают на график.",
              {curve("Часы", amber, gap, 2)});
    Series prices;
    for (std::size_t k = 1; k < b.size(); ++k)
        prices.push_back(b[k].close);
    auto *price_chart = chart(l, "Цена на тех же свечах", "Положение курсора и масштаб синхронизированы.",
                              {curve("Цена", teal, prices, 2)});
    link(gaps, price_chart);
    note(l, QString("Пауз — %1. %2 Совпадающих интервалов доходности по всем рядам — %3.")
                .arg(jumps)
                .arg(d->calendar.isEmpty()
                         ? "Календарь не сверялся. Для MOEX откройте «Качество данных»."
                         : QString("Торговых дат без свечи — %1.").arg(absences(b, d->calendar)))
                .arg(r->m.observations));
    note(l, "Начните со «Сделок на свечах». Затем сравните результат с удержанием и проверьте влияние лучших "
            "входов. Графики открываются на весь экран правой кнопкой мыши или клавишей F11.");
}
void calendar(QVBoxLayout *l, Data d, Results r) {
    const auto &b = d->assets[0];
    std::map<int, Series> years;
    std::map<QDate, double> days;
    for (std::size_t j = 0; j < b.size(); ++j) {
        const auto date = day(b[j]);
        auto &months = years[date.year()];
        if (months.empty())
            months.resize(12, quant::unavailable());
        auto &v = months[date.month() - 1];
        const auto &eq = r->t.base.equity;
        if (eq[j] <= 0)
            continue;
        const auto rel = eq[j + 1] / eq[j];
        v = (std::isfinite(v) ? 1 + v : 1) * rel - 1;
        days[date] = (1 + days[date]) * rel - 1;
    }
    note(l, "Доходность стратегии по месяцам", true);
    auto *t =
        table(l, {"Год", "Янв", "Фев", "Мар", "Апр", "Май", "Июн", "Июл", "Авг", "Сен", "Окт", "Ноя", "Дек"},
              int(years.size()));
    t->horizontalHeader()->setMinimumSectionSize(65);
    int j = 0;
    for (auto &item : years) {
        cell(t, j, 0, QString::number(item.first));
        for (int k = 0; k < 12; ++k)
            cell(t, j, k + 1, pct(item.second[k]), item.second[k]);
        ++j;
    }
    auto *select = new QComboBox;
    for (auto &kv : days) {
        const auto month = kv.first.toString("yyyy-MM");
        if (!select->count() || select->itemText(select->count() - 1) != month)
            select->addItem(month);
    }
    select->setAccessibleName("Выбрать месяц");
    l->addWidget(select);
    auto *daily = table(l, {"Пн", "Вт", "Ср", "Чт", "Пт", "Сб", "Вс"}, 6);
    auto show = [days = std::move(days), daily, d](QString month) {
        daily->clearContents();
        auto first = QDate::fromString(month + "-01", Qt::ISODate);
        for (int i = 0; i < first.daysInMonth(); ++i) {
            const auto date = first.addDays(i);
            auto found = days.find(date);
            double x = found == days.end() ? quant::unavailable() : found->second;
            auto label = pct(x);
            if (found == days.end() && d->calendar.contains(date)) {
                if (d->calendar.value(date) == 1)
                    label = "нет свечи";
                if (d->calendar.value(date) == 0)
                    label = "закрыто";
            }
            cell(daily, (first.dayOfWeek() - 1 + i) / 7, date.dayOfWeek() - 1,
                 QString::number(i + 1) + "   " + label, x);
        }
    };
    QObject::connect(select, &QComboBox::currentTextChanged, daily, show);
    select->setCurrentIndex(select->count() - 1);
    show(select->currentText());
    note(l, "Составная доходность капитала по дате начала свечи. Крайние месяцы могут быть неполными. "
            "Прочерк означает отсутствие наблюдения.");
}
void trades(QVBoxLayout *l, Data d, Results r) {
    const auto &b = d->assets[0];
    auto *w = new VisualChart;
    w->setMinimumHeight(320);
    l->addWidget(w, 1);
    auto *position = new QSlider(Qt::Horizontal);
    position->setAccessibleName("Последняя видимая свеча");
    position->setRange(std::min<int>(100, int(b.size())), int(b.size()));
    position->setValue(int(b.size()));
    l->addWidget(position);
    auto *expand = new QCheckBox("Показать второй масштаб под сделками");
    l->addWidget(expand);
    auto *larger = new VisualChart;
    larger->setVisible(false);
    larger->setMinimumHeight(270);
    l->addWidget(larger);
    auto show = [d, r, w, expand, larger](int end) {
        QVector<Candle> bars;
        QVector<QPointF> fills;
        for (int i = 0; i < end; ++i) {
            auto &bar = d->assets[0][i];
            bars.push_back({bar.time, bar.open, bar.high, bar.low, bar.close, bar.volume});
            const auto &step = r->t.base.trace.at(i);
            for (int k = 0; k < step.fill_count; ++k) {
                const auto &fill = step.fills[k];
                if (fill.quantity)
                    fills.append({double(i), fill.quantity > 0 ? fill.price : -fill.price});
            }
        }
        w->set_candles(bars, "Исполнения  ·  ▲ покупка     ▼ продажа",
                       "Нажмите на свечу. Ползунок перемещает окно, колесо меняет масштаб.");
        w->set_trades(fills);
        larger->setVisible(expand->isChecked());
        if (!expand->isChecked())
            return;
        const bool intraday = d->assets[0][0].end - d->assets[0][0].time < 20 * 3600000LL;
        QVector<Candle> grouped;
        QDate previous;
        for (int i = 0; i < end; ++i) {
            const auto date = day(d->assets[0][i]);
            const auto key = intraday ? date : date.addDays(1 - date.dayOfWeek());
            const auto &candle = bars[i];
            if (previous != key) {
                grouped.append(candle);
                previous = key;
            } else {
                auto &g = grouped.last();
                g.high = std::max(g.high, candle.high);
                g.low = std::min(g.low, candle.low);
                g.close = candle.close;
                g.volume += candle.volume;
            }
        }
        if (grouped.size() < 3) {
            larger->clear("Нужны как минимум три разных дня или недели.");
            return;
        }
        grouped.removeLast();
        grouped.removeFirst();
        larger->set_candles(
            grouped, intraday ? "По дням сессии" : "По неделям с понедельника",
            "Объединены доступные свечи. Крайние группы исключены, пропуски внутри возможны.");
    };
    QObject::connect(expand, &QCheckBox::toggled, w, [show, position] { show(position->value()); });
    show(position->value());
    QObject::connect(position, &QSlider::valueChanged, w, show);
    auto *detail = note(l, "");
    auto explain = [d, r, detail](int i) {
        const auto &tr = r->t.base.trace.at(i);
        QString desc = QString("%1   •   Вход %2   ·   Выход %3   ·   Позиция %4 → %5   ·   Капитал %6")
                           .arg(stamp(d->assets[0][i]), tr.entry_condition ? "да" : "нет",
                                tr.exit_condition ? "да" : "нет")
                           .arg(tr.units_before)
                           .arg(tr.units_after)
                           .arg(number(tr.equity, 2));
        for (int k = 0; k < tr.fill_count; ++k) {
            auto &f = tr.fills[k];
            desc += QString("\n%1 шт. по %2   •   %3   •   комиссия %4")
                        .arg(f.quantity)
                        .arg(number(f.price), execution_reason(f.reason), number(f.fee, 2));
        }
        if (!tr.fill_count)
            desc += "\nНа этой свече исполнения не было. " + execution_gate(tr.gate);
        detail->setText(desc);
    };
    QObject::connect(w, &VisualChart::candle_selected, detail, explain);
    int last = int(b.size() - 1);
    while (last > 0 && !r->t.base.trace[last].fill_count)
        --last;
    explain(last ? last : int(b.size() - 1));
    note(l, "Вход и выход показывают условия на закрытии. Маркеры указывают на виртуальные исполнения с "
            "учётом издержек и задержки сигнала.");
}
void comparison(QVBoxLayout *l, Results r) {
    auto &scenarios = r->t.comparison;
    auto *t = table(l, {"Вариант", "Итог", "Просадка", "Исполнения", "Комиссия"}, int(scenarios.size()));
    auto *buttons = new QHBoxLayout;
    l->addLayout(buttons);
    auto *w = new VisualChart;
    l->addWidget(w, 1);
    w->setMinimumHeight(300);
    QVector<QCheckBox *> choices;
    int j = 0;
    for (auto &s : scenarios) {
        auto name = QString::fromStdString(s.name);
        auto &m = s.metrics;
        row(t, j++,
            {name, pct(m.total_return), pct(m.max_drawdown), QString::number(m.fills), number(m.fees, 2)});
        auto *c = new QCheckBox(name);
        buttons->addWidget(c);
        c->setChecked(true);
        choices.append(c);
    }
    auto refresh = [r, choices, w] {
        const QColor colors[] = {teal, amber, blue, red};
        QVector<PlotLine> lines;
        for (int i = 0; i < choices.size(); ++i)
            if (choices[i]->isChecked())
                lines.append(curve(choices[i]->text(), colors[i], r->t.comparison[i].equity, 0));
        if (lines.isEmpty())
            w->clear("Выберите вариант сверху");
        else
            w->set_lines(lines, "Капитал", "Одинаковый начальный баланс. Варианты можно скрывать.");
    };
    for (auto *c : choices)
        QObject::connect(c, &QCheckBox::toggled, w, refresh);
    refresh();
    note(l, "Ступени фиксируют часть остатка на следующем открытии. Стоп следует за максимумом предыдущих "
            "закрытий. Исключение лучших входов использует известный итог только для ретроспективного "
            "стресс-теста.");
}
void sensitivity(QVBoxLayout *l, Results r) {
    auto &s = r->t;
    note(l, "Чувствительность к периодам SMA", true);
    QStringList h = {"Быстрая ↓"};
    for (auto slow : s.slow)
        h.append(QString::number(slow));
    auto *t = table(l, h, int(s.fast.size()));
    for (int i = 0; i < int(s.fast.size()); ++i) {
        cell(t, i, 0, QString::number(s.fast[i]));
        for (int j = 0; j < int(s.slow.size()); ++j)
            cell(t, i, j + 1, pct(s.grid[i][j]), s.grid[i][j]);
    }
    note(l, "По горизонтали — медленная SMA. В каждой ячейке проверяется пересечение двух средних с вашими "
            "издержками и защитой. Прочерк означает несовместимые окна или недостаток свечей.");
    note(l, QString("Исходные правила   ·   Пропущено прибыльных входов — %1   ·   Первая комиссия с итогом "
                    "≤ 0 на сетке 0…100 б.п. с шагом 2 — %2.")
                .arg(s.excluded)
                .arg(std::isfinite(s.first_loss_fee) ? number(s.first_loss_fee, 0) + " б.п." : "не найдена"));
    auto *reg = table(l, {"Режим цены за 20 свечей", "Наблюдений", "Итог по режиму"}, 3);
    for (int i = 0; i < 3; ++i) {
        cell(reg, i, 0, QStringList{"Рост > 2 %", "Снижение > 2 %", "От −2 до +2 %"}[i]);
        cell(reg, i, 1, QString::number(s.regime_counts[i]));
        cell(reg, i, 2, pct(s.regimes[i]), s.regimes[i]);
    }
    note(l, "Режим определяется до начала свечи. Доходности стратегии внутри каждого режима перемножаются, "
            "первые 21 свеча отведены на определение режима.");
}
void price(QVBoxLayout *l, Data d, Results r) {
    const auto &f = r->f;
    const auto &best = f.candidates.front();
    note(l,
         QString("ARIMA (%1, 1, %2)   ·   по %3   ·   следующий шаг %4")
             .arg(best.p)
             .arg(best.q)
             .arg(d->bic ? "BIC" : "AIC", number(best.next, 2)),
         true);
    Series actual;
    for (auto i = f.training; i < d->assets[0].size(); ++i)
        actual.push_back(d->assets[0][i].close);
    chart(l, "Проверка на последних 20 %",
          "Параметры заморожены. Прогноз каждого шага использует уже известные закрытия.",
          {curve("Цена", teal, actual, int(f.training + 1)),
           curve("Прогноз", amber, best.predictions, int(f.training + 1))});
    auto *t = table(l, {"p / q", "AIC", "BIC", "MAE", "RMSE", "MASE", "JB", "Q(4)", "ARCH(4)"}, 6);
    int i = 0;
    for (auto &c : f.candidates) {
        auto &z = c.residuals;
        row(t, i++,
            {QString("%1 / %2").arg(c.p).arg(c.q), number(c.aic, 1), number(c.bic, 1), number(c.mae),
             number(c.rmse), number(c.mase), number(z.jarque_bera), number(z.ljung_box), number(z.arch_lm)});
    }
    note(l, "Меньшие AIC/BIC предпочтительны на обучении. MAE и RMSE измеряются в единицах цены, MASE "
            "сравнивает ошибку с масштабом изменений на обучении. Последние три столбца — статистики "
            "остатков, без точных p-значений. Это учебный прогноз.");
}
void volatility(QVBoxLayout *l, Data d, Results r) {
    QVector<PlotLine> lines;
    auto *t = table(l, {"Модель", "ω", "α", "β", "γ", "log L", "Следующая σ"}, 3);
    int i = 0;
    for (auto &v : r->f.volatility) {
        const auto name = QString::fromStdString(v.model);
        if (!v.sigma.empty())
            lines.append(curve(name, i == 0 ? teal : i == 1 ? blue : amber, v.sigma, 2));
        row(t, i++,
            {name, number(v.omega, 5), number(v.alpha), number(v.beta), number(v.gamma),
             number(v.log_likelihood, 1), pct(v.next)});
    }
    chart(l, "Условная волатильность", "Стандартное отклонение за интервал свечи, в долях единицы.", lines);
    note(l, "Параметры оценены на всём видимом периоде в процентных единицах. GARCH учитывает прошлые шоки, "
            "EGARCH и GJR допускают разную реакцию на знак шока. Оценки внутри выборки не являются "
            "независимой проверкой.");
    const auto &f = r->f;
    if (std::isfinite(f.cusum))
        note(l, QString("Кандидат на смену среднего    •    %1    •    пик CUSUM %2. Это повод проверить "
                        "период, не доказательство смены режима.")
                    .arg(stamp(d->assets[0].at(f.change_point)), number(f.cusum)));
}
void risk(QVBoxLayout *l, Results r) {
    const auto &f = r->f;
    note(l,
         QString("Потери за свечу     VaR 95 %   %1     ·     ES 95 %   %2").arg(pct(f.var95), pct(f.es95)),
         true);
    note(l, "VaR показывает границу худших 5 % наблюдений, ES — их среднюю потерю. Отрицательное значение "
            "означает прирост.");
    chart(l, "Монте-Карло  ·  ближайшие 30 свечей", "1 000 путей, фиксированное начальное число 42.",
          {curve("5 %", red, f.p05), curve("Медиана", teal, f.median), curve("95 %", blue, f.p95)});
    note(l, "Сценарии используют независимые нормальные логарифмические доходности с параметрами всей "
            "выборки. Диапазон между линиями относится к каждому шагу отдельно. Скачки и зависимость "
            "волатильности могут сделать реальные потери больше.");
}
void pairs_page(QVBoxLayout *l, Data d, Results r) {
    auto &m = r->m;
    if (m.pair_observations < 3) {
        note(l, "Загрузите хотя бы две акции с общими интервалами свечей.");
        return;
    }
    note(l,
         QString("%1  /  %2     ·     α %3 за свечу     β %4")
             .arg(d->names[0], d->names[d->peer], pct(m.alpha), number(m.beta)),
         true);
    note(l,
         QString("Согласовано %1 доходностей только этой пары. База регрессии — %2. Для "
                 "сравнения с IMOEX загрузите дневные свечи и нажмите кнопку сверки индекса в лаборатории.")
             .arg(m.pair_observations)
             .arg(d->names[d->peer]));
    if (!m.rolling.empty())
        chart(l, "Скользящая корреляция", QString("Окно — %1 пар доходностей.").arg(d->window),
              {curve("Корреляция", teal, m.rolling, d->window)});
    if (!std::isfinite(m.eg)) {
        note(l, "Для теста связи нужно минимум 50 общих доходностей и ненулевой разброс остатков.");
        return;
    }
    note(l, QString("Энгл — Грейндж   •   статистика %1, порог 5 % %2, коэффициент хеджирования %3. %4")
                .arg(number(m.eg), number(m.critical), number(m.hedge),
                     m.eg < m.critical ? "Нулевая гипотеза отсутствия коинтеграции отвергается."
                                       : "Оснований отвергнуть отсутствие коинтеграции недостаточно."));
    note(l, "Первые 60 % общих наблюдений задают регрессию логарифмов цен. Предполагаются ряды I(1). Для "
            "остатков использован ADF без константы и дополнительных лагов. Выбор пары по итогам теста "
            "вносит смещение.");
    chart(l, "Отклонение спреда", "В стандартных отклонениях обучающего периода.",
          {curve("Z", amber, m.spread)});
    if (!m.pair_equity.empty()) {
        chart(l, "Парный эксперимент  ·  после обучения",
              QString("Начальный капитал 1. Изменений позиции — %1.").arg(m.pair_fills),
              {curve("Капитал", teal, m.pair_equity)});
        note(l,
             "При |Z| ≥ 2 открываются противоположные позиции на следующем открытии. Выход при пересечении "
             "нуля или на последнем закрытии. Включены пропорциональная комиссия, половина спреда и "
             "проскальзывание. Дробные доли без платы за заём, лотов, маржи и фиксированной комиссии.");
    } else
        note(l, "При неположительном коэффициенте хеджирования двухсторонний эксперимент отключён.");
}
void portfolio(QVBoxLayout *l, Data d, Results r) {
    const auto &m = r->m;
    if (r->t.portfolio_unavailable)
        note(l, "Общий счёт недоступен. Проверьте лоты, шаг цены, лимиты и пересечение свечей.");
    if (!r->t.portfolio.empty()) {
        chart(l, "Ваши правила на корзине", "Общий баланс, входы и выходы на следующем общем открытии.",
              {curve("Капитал", teal, r->t.portfolio, 0)});
        note(l, QString("Перенесены выражения, периоды, издержки и лимиты потерь. Доля на бумагу до %1. "
                        "Пересмотр каждые 20 свечей. Без ступеней, задержек и защитных стопов отдельного "
                        "инструмента.")
                    .arg(pct(std::min(d->config.allocation, .8 / d->assets.size()))));
        auto *info = table(l, {"Бумага", "Лот", "Шаг цены"}, int(d->contracts.size()));
        int j = 0;
        for (const auto &c : d->contracts)
            row(info, j++,
                {QString::fromStdString(c.symbol), QString::number(c.lot),
                 c.tick > 0 ? QString::number(c.tick, 'g', 10) : "без округления"});
        if (!d->fallback.empty())
            note(l, "Условные параметры (лот 1, без округления) для " + d->fallback.join(", ") +
                        ". Проверьте спецификацию до интерпретации.");
    }
    if (m.frontier.empty()) {
        note(l, "Нужны общие доходности минимум двух инструментов с ненулевой дисперсией.");
        return;
    }
    note(l, "Портфели Марковица и равный вклад в риск", true);
    QStringList labels = {"Модель", "Среднее", "Риск σ"};
    labels.append(d->names);
    auto *t = table(l, labels, int(m.frontier.size() + 1));
    int i = 0;
    auto add = [&](QString label, const Allocation &a) {
        if (a.weights.empty()) {
            cell(t, i, 0, "Нет сходимости");
            return;
        }
        QStringList line = {label, pct(a.mean), pct(a.sigma)};
        for (auto v : a.weights)
            line.append(pct(v));
        row(t, i++, line);
    };
    add("Мин. риск", m.frontier.front());
    for (std::size_t j = 1; j < m.frontier.size(); ++j)
        add(QString::number(j), m.frontier[j]);
    add("Паритет", m.parity);
    note(l, "Точки рассчитаны по выборочным средним и ковариациям на видимом периоде. Веса неотрицательны и "
            "в сумме дают 100 %. Таблица описывает историю и не участвует в расчёте капитала выше.");
}
void actions(QVBoxLayout *l, Data d) {
    note(l, "Модель полной доходности  ·  локальный сценарий", true);
    note(l, "Выберите первую свечу после события. Укажите дивиденд на старую акцию и количество новых акций "
            "взамен одной старой. Условие модели — событие известно к этому открытию.");
    auto *control = new QHBoxLayout;
    l->addLayout(control);
    auto *at = new QComboBox;
    for (std::size_t i = 1; i < d->assets[0].size(); ++i)
        at->addItem(stamp(d->assets[0][i]));
    at->setCurrentIndex(at->count() / 2);
    auto *cash = new QDoubleSpinBox;
    cash->setRange(0, 1e6);
    cash->setPrefix("Выплата  ");
    auto *split = new QDoubleSpinBox;
    split->setDecimals(4);
    split->setRange(.0001, 10000);
    split->setValue(1);
    split->setPrefix("Новых  ");
    auto *go = new QPushButton("Применить");
    control->addWidget(at);
    control->addWidget(cash);
    control->addWidget(split);
    control->addWidget(go);
    auto *w = new VisualChart;
    w->setMinimumHeight(300);
    l->addWidget(w, 1);
    auto *history = note(l, "");
    auto *reset = new QPushButton("Очистить события");
    l->addWidget(reset);
    auto events = std::make_shared<std::map<std::int64_t, Action>>();
    auto draw = [d, at, cash, split, w, events, history] {
        auto &b = d->assets[0];
        const auto t = b.at(at->currentIndex() + 1).time;
        try {
            auto candidate = *events;
            if (cash->value() == 0 && split->value() == 1)
                candidate.erase(t);
            else
                candidate[t] = {t, t, cash->value(), split->value()};
            if (candidate.size() > 100) {
                history->setText("Допускается до 100 событий.");
                return;
            }
            std::vector<Action> list;
            for (const auto &item : candidate)
                list.push_back(item.second);
            auto model = total_return_index(b, list);
            *events = std::move(candidate);
            QVector<QPointF> markers;
            QStringList labels;
            for (std::size_t i = 1; i < b.size(); ++i) {
                const auto item = events->find(b[i].time);
                if (item != events->end()) {
                    const auto &a = item->second;
                    markers.append({double(i + 1), model[i]});
                    labels << QString("%1   ·   выплата %2   ·   множитель %3")
                                  .arg(stamp(b[i]), number(a.cash_per_old_share),
                                       number(a.shares_per_old_share, 4));
                }
            }
            history->setText(labels.join("\n"));
            w->set_lines(
                {curve("Без поправки", blue, total_return_index(b, {})), curve("С событием", teal, model)},
                "Индекс с базой 100", "Реинвестирование выплаты при закрытии без учёта налога.");
            w->set_markers(markers);
        } catch (const std::exception &) {
            w->clear("Проверьте параметры события.");
        }
    };
    QObject::connect(go, &QPushButton::clicked, w, draw);
    QObject::connect(reset, &QPushButton::clicked, w, [=] {
        events->clear();
        cash->setValue(0);
        split->setValue(1);
        draw();
    });
    note(l, "Можно добавить до 100 событий. Повторный выбор даты заменяет её условия. Выплата 0 и множитель "
            "1 удаляют событие. При уходе из раздела список очищается.");
    draw();
    note(l, "Условное событие не меняет исходные свечи или стратегию. Дата реестра сама по себе не "
            "указывает, когда цена перестала включать дивиденд.");
}
void lesson(QVBoxLayout *l, Results r) {
    note(l, "Как увидеть подглядывание в будущее", true);
    note(l, "Обе линии построены на одном синтетическом ряду из 100 изменений. Попробуйте объяснить, почему "
            "одна из линий ни разу не падает.");
    auto *answer = new QCheckBox("Показать объяснение");
    l->addWidget(answer);
    chart(l, "ДЕМО  ·  одинаковый старт 100",
          "Отдельный искусственный пример без комиссий и связи с вашим счётом.",
          {curve("А", blue, r->t.honest, 0), curve("Б", amber, r->t.hindsight, 0)});
    auto *why =
        note(l, "А входит после положительного изменения. Б заранее видит знак будущего изменения и "
                "пропускает каждый убыток. Такую кривую невозможно воспроизвести в момент принятия решения.");
    why->hide();
    QObject::connect(answer, &QCheckBox::toggled, why, &QWidget::setVisible);
}
void dictionary(QVBoxLayout *l) {
    note(l, "Что означают результаты", true);
    auto *query = new QLineEdit;
    query->setPlaceholderText("Найти термин или формулу");
    l->addWidget(query);
    const QStringList items = {
        "ARIMA  ·  в модели (p,1,q) прогнозируется изменение цены на основе p прошлых изменений и q ошибок.",
        "AIC / BIC  ·  −2 log L + 2k или −2 log L + k ln n. Штраф за количество параметров k сдерживает "
        "переобучение.",
        "MAE / RMSE  ·  средняя абсолютная ошибка и корень из средней квадратичной ошибки. RMSE сильнее "
        "реагирует на большие промахи.",
        "MASE  ·  MAE на проверке, делённая на средний модуль изменения цены на обучении.",
        "JB  ·  статистика Жарка — Бера проверяет нормальность остатков по асимметрии и эксцессу.",
        "Q(4)  ·  тест Льюнга — Бокса проверяет отсутствие автокорреляции до четвёртого лага.",
        "ARCH(4)  ·  nR² регрессии квадратов ошибок на их прошлые значения. Проверяется отсутствие "
        "зависимости дисперсии.",
        "GARCH  ·  hₜ = ω + α ε²ₜ₋₁ + β hₜ₋₁. h — условная дисперсия. В GJR у отрицательных шоков есть "
        "дополнительный коэффициент γ.",
        "CUSUM  ·  накопленная сумма отклонений от среднего, нормированная корнем из суммы квадратов "
        "отклонений.",
        "VaR / ES  ·  граница потерь и средняя потеря среди худших наблюдений. Максимальный убыток этими "
        "оценками не ограничен.",
        "α / β  ·  β = cov(r, b) / var(b). α = среднее r − β × среднее b. Оценка на интервал свечи, ставка "
        "без риска принята равной нулю.",
        "Паритет риска  ·  веса уравнивают вклады wᵢ(Σw)ᵢ. Марковиц минимизирует wᵀΣw при заданной средней "
        "доходности.",
        "Базисный пункт  ·  1 б.п. = 0,01 %. В экспериментах учитывается комиссия на каждое исполнение.",
        "Прочерк  ·  недостаточно наблюдений, нулевая дисперсия или неопределённая величина."};
    for (auto &text : items) {
        auto *w = note(l, text);
        QObject::connect(query, &QLineEdit::textChanged, w, [w](const QString &q) {
            w->setVisible(w->text().contains(q.trimmed(), Qt::CaseInsensitive));
        });
    }
}
void screener(QVBoxLayout *l, Data d) {
    note(l, "Скринер выбранных бумаг", true);
    note(l, "Только последние закрытые свечи с совпадающим началом и концом двух интервалов. "
            "Устаревшие ряды исключены. Оборот оценён как объём × цена закрытия.");
    auto *sort = new QComboBox;
    sort->addItems(
        {"Лидеры роста", "Лидеры падения", "Оборот", "Относительный объём", "Разрыв открытия по модулю"});
    sort->setAccessibleName("Ранжировать по показателю");
    l->addWidget(sort);
    auto *filter = new QCheckBox("Только объём от двух средних или разрыв от 2 %");
    l->addWidget(filter);
    const auto &b = d->assets.front();
    struct Rank {
        QString name;
        double ret, cash, volume, gap;
    };
    std::vector<Rank> all;
    for (int k = 0; k < d->names.size(); ++k) {
        const auto &a = d->assets[k];
        if (a.size() < 2 || a.back().end != b.back().end || a.back().time != b.back().time ||
            a[a.size() - 2].time != b[b.size() - 2].time || a[a.size() - 2].end != b[b.size() - 2].end)
            continue;
        double avg = 0;
        if (a.size() >= 21)
            for (auto i = a.size() - 21; i < a.size() - 1; ++i)
                avg += a[i].volume / 20;
        const double prior = a[a.size() - 2].close;
        all.push_back({d->names[k], a.back().close / prior - 1, a.back().volume * a.back().close,
                       avg > 0 ? a.back().volume / avg : -1, a.back().open / prior - 1});
    }
    auto *t = table(l, {"Тикер", "Изменение", "Оборот ≈", "Объём / 20", "Разрыв"}, int(all.size()));
    auto *info = note(l, "");
    auto update = [all, sort, filter, t, info, total = d->names.size()] {
        auto rows = all;
        const int key = sort->currentIndex();
        auto value = [key](const Rank &v) {
            switch (key) {
            case 1:
                return -v.ret;
            case 2:
                return v.cash;
            case 3:
                return v.volume;
            case 4:
                return std::abs(v.gap);
            default:
                return v.ret;
            }
        };
        std::stable_sort(rows.begin(), rows.end(),
                         [&](const auto &x, const auto &y) { return value(x) > value(y); });
        t->setRowCount(int(rows.size()));
        int i = 0;
        for (const auto &v : rows) {
            if (filter->isChecked() && v.volume < 2 && std::abs(v.gap) < .02)
                continue;
            cell(t, i, 0, v.name);
            cell(t, i, 1, pct(v.ret), v.ret);
            cell(t, i, 2, number(v.cash, 0));
            cell(t, i, 3, v.volume < 0 ? "—" : number(v.volume, 2) + " ×", v.volume >= 2 ? .1 : 0);
            cell(t, i++, 4, pct(v.gap), v.gap);
        }
        t->setRowCount(i);
        info->setText(QString("Показано %1 из %2. Исключено по времени — %3. Объём сравнивается с 20 "
                              "предыдущими свечами без текущей.")
                          .arg(i)
                          .arg(total)
                          .arg(total - rows.size()));
    };
    QObject::connect(sort, &QComboBox::currentIndexChanged, t, update);
    QObject::connect(filter, &QCheckBox::toggled, t, update);
    update();
    note(l, "Сравнение секторов", true);
    note(l, "Назначьте группы вручную. Цвет показывает среднюю доходность последней свечи при равных весах. "
            "Группы действуют до ухода со страницы.");
    auto *sectors = new QGridLayout;
    l->addLayout(sectors);
    QVector<QComboBox *> inputs;
    for (int i = 0; i < int(all.size()); ++i) {
        auto *input = new QComboBox;
        input->addItems({"Не задан", "Финансы", "Нефть и газ", "Металлы", "Технологии", "Связь", "Торговля",
                         "Энергетика", "Другое"});
        input->setAccessibleName("Сектор " + all[i].name);
        inputs.append(input);
        sectors->addWidget(new QLabel(all[i].name), i / 3, 2 * (i % 3));
        sectors->addWidget(input, i / 3, 2 * (i % 3) + 1);
    }
    auto *heat = table(l, {"Группа", "Число бумаг", "Среднее", "Разрыв", "Оборот ≈"}, int(all.size()));
    auto aggregate = [inputs, all, heat] {
        QMap<QString, Series> values;
        for (int i = 0; i < inputs.size(); ++i) {
            auto &v = values[inputs[i]->currentText()];
            if (v.empty())
                v.assign(4, 0.);
            v[0] += 1;
            v[1] += all[i].ret;
            v[2] += all[i].gap;
            v[3] += all[i].cash;
        }
        heat->setRowCount(values.size());
        int index = 0;
        for (auto it = values.cbegin(); it != values.cend(); ++it) {
            const auto &v = it.value();
            cell(heat, index, 0, it.key());
            cell(heat, index, 1, QString::number(int(v[0])));
            cell(heat, index, 2, pct(v[1] / v[0]), v[1] / v[0]);
            cell(heat, index, 3, pct(v[2] / v[0]), v[2] / v[0]);
            cell(heat, index++, 4, number(v[3], 0));
        }
    };
    for (auto *input : inputs)
        QObject::connect(input, &QComboBox::currentIndexChanged, heat, aggregate);
    aggregate();
    std::map<std::pair<qint64, qint64>, Series> common;
    for (const auto &a : d->assets) {
        int k = int(&a - d->assets.data());
        for (const auto &bar : a) {
            auto &p = common[{bar.time, bar.end}];
            if (int(p.size()) == k)
                p.push_back(bar.close);
        }
    }
    Matrix values(d->assets.size());
    for (const auto &entry : common)
        if (entry.second.size() == values.size())
            for (std::size_t i = 0; i < values.size(); ++i)
                values[i].push_back(entry.second[i]);
    if (values[0].size() < 2) {
        note(l, "Слишком мало общих интервалов для графика.");
        return;
    }
    QVector<PlotLine> lines;
    const QVector<QColor> palette{teal, blue, amber, red, QColor("#bb91fe"), QColor("#f99663")};
    for (int k = 0; k < d->names.size(); ++k) {
        const auto start = values[k][0];
        for (auto &x : values[k])
            x = x / start * 100;
        lines.append(curve(d->names[k], palette[k], values[k]));
    }
    chart(l, "Сравнение цен от 100", "Только общие интервалы, по горизонтали номер наблюдения. Без выплат.",
          lines);
}
void review(QVBoxLayout *l, Data d, Results r) {
    note(l, "Разбор опыта", true);
    for (const auto &line : interpret(*d, *r))
        note(l, line);
    note(l, "Работа модулей", true);
    for (const auto &line : r->diagnostics)
        note(l, line);
    note(l, "Изменение критерия затрагивает прогноз. Выбор пары и окна влияет на совместные ряды. "
            "Параметры выхода и исключения запускают прогоны правил. При закрытии студии кэш сбрасывается.");
}
void template_page(QVBoxLayout *l, Data d) {
    note(l, "Сравните правила в одинаковых условиях", true);
    note(l, "Каждый вариант стартует с одним капиталом и вашими издержками. Пропускаем слишком длинные окна. "
            "Подбор по одной истории повышает риск переобучения. Для проверки зафиксируйте правило и "
            "откройте новый период.");
    auto *run = new QPushButton("Сравнить 35 вариантов");
    run->setObjectName("compareTemplates");
    l->addWidget(run);
    auto *message = note(l, "Расчёт запустится только по кнопке. Переход в другой раздел его отменит.");
    auto *t = table(l, {"Модель", "Итог", "Просадка", "Сделки", "Комиссии", "Оборот"}, 10);
    t->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    t->setRowCount(0);
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    auto *watcher = new QFutureWatcher<std::vector<Score>>(run);
    QObject::connect(run, &QObject::destroyed, [cancel] { cancel->store(true); });
    QObject::connect(run, &QPushButton::clicked, run, [=] {
        run->setEnabled(false);
        message->setText("Выполняются независимые прогоны…");
        watcher->setFuture(QtConcurrent::task([d, cancel] {
                               try {
                                   return compare_templates(d->assets.front(), d->config, cancel.get());
                               } catch (const std::exception &) {
                                   return std::vector<Score>{};
                               }
                           })
                               .withPriority(-1)
                               .spawn());
    });
    QObject::connect(watcher, &QFutureWatcher<std::vector<Score>>::finished, t, [=] {
        const auto scores = watcher->result();
        message->setText(
            scores.empty()
                ? "Не удалось выполнить прогон. Проверьте периоды и параметры счёта."
                : QString("Выполнено %1 из 35. Порядок соответствует библиотеке правил.").arg(scores.size()));
        t->setRowCount(int(scores.size()));
        int i = 0;
        for (auto &s : scores) {
            const auto &m = s.metrics;
            row(t, i++,
                {QString::fromStdString(s.name), pct(m.total_return), pct(m.max_drawdown),
                 QString::number(m.closed_trades), number(m.fees, 2), number(m.turnover)});
        }
        if (scores.empty())
            run->setEnabled(true);
    });
}
void benchmark_page(QVBoxLayout *l, Results r) {
    note(l, "Риск по сравнению с удержанием", true);
    if (r->t.comparison.size() < 2) {
        note(l, "Нужен завершённый расчёт правил.");
        return;
    }
    auto *form = new QFormLayout;
    auto input = [form](QString label, double minimum, double maximum) {
        auto *field = new QDoubleSpinBox;
        field->setRange(minimum, maximum);
        field->setDecimals(4);
        field->setSuffix(" %");
        form->addRow(label, field);
        return field;
    };
    auto *rate = input("Безрисковая ставка за одну свечу", -99., 100.);
    auto *tax = input("Условный сбор с положительной прибыли", 0, 100);
    auto *inflation = input("Инфляция за весь период", -99., 10000.);
    l->addLayout(form);
    auto *t = table(l, {"Сценарий", "α", "β", "Трейнор", "Omega", "Ulcer", "TE", "IR", "Итог¹"},
                    int(r->t.comparison.size()));
    t->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    auto apply = [=] {
        int i = 0;
        for (const auto &s : r->t.comparison) {
            RelativeRisk z;
            try {
                z = relative_risk(s.equity, r->t.comparison[1].equity, rate->value() * .01);
            } catch (const std::invalid_argument &) {
            }
            const double nominal = s.metrics.total_return;
            const double real =
                (1 + nominal - std::max(0., nominal) * tax->value() * .01) / (1 + inflation->value() * .01) -
                1;
            row(t, i++,
                {QString::fromStdString(s.name), pct(z.alpha), number(z.beta), pct(z.treynor),
                 number(z.omega), pct(z.ulcer), pct(z.tracking_error), number(z.information), pct(real)});
        }
    };
    for (auto *widget : {rate, tax, inflation})
        QObject::connect(widget, &QDoubleSpinBox::valueChanged, t, apply);
    apply();
    note(l, "Ориентир — удержание той же бумаги. α и β оценены по избыточной доходности. Трейнор делит "
            "среднюю избыточную доходность на β. "
            "Omega делит сумму превышений ставки на сумму недоборов. Ulcer — среднеквадратичная просадка.");
    note(l, "TE — выборочное отклонение разности доходностей. IR — средняя разность, делённая на TE. Метрики "
            "за интервал свечи, без годового пересчёта. "
            "¹ Сбор и инфляция меняют только последний столбец и сбрасываются при уходе со страницы. Это "
            "условная модель, не расчёт налогов.");
}
void render_page(QScrollArea *viewport, int index, Data d, Results r) {
    auto *page = new QWidget;
    auto *l = new QVBoxLayout(page);
    l->setContentsMargins(16, 10, 16, 14);
    l->setSpacing(12);
    const bool needs_rules = (index >= 1 && index <= 4) || index == 11;
    const bool needs_model = index >= 5 && index <= 7;
    if (needs_rules && !r->trial_error.isEmpty())
        note(l, r->trial_error);
    else if (needs_model && !r->forecast_error.isEmpty())
        note(l, r->forecast_error);
    else if (index == 8 && !r->market_error.isEmpty())
        note(l, r->market_error);
    else
        switch (index) {
        case 0:
            for (const auto &msg : {r->trial_error, r->forecast_error, r->market_error})
                if (!msg.isEmpty())
                    note(l, msg);
            overview(l, d, r);
            note(l, r->diagnostics.join("   /   "));
            break;
        case 1:
            calendar(l, d, r);
            break;
        case 2:
            trades(l, d, r);
            break;
        case 3:
            comparison(l, r);
            break;
        case 4:
            sensitivity(l, r);
            break;
        case 5:
            price(l, d, r);
            break;
        case 6:
            volatility(l, d, r);
            break;
        case 7:
            risk(l, r);
            break;
        case 8:
            pairs_page(l, d, r);
            break;
        case 9:
            if (!r->market_error.isEmpty())
                note(l, r->market_error);
            if (!r->trial_error.isEmpty())
                note(l, r->trial_error);
            portfolio(l, d, r);
            break;
        case 10:
            actions(l, d);
            break;
        case 11:
            lesson(l, r);
            break;
        case 13:
            screener(l, d);
            break;
        case 15:
            template_page(l, d);
            break;
        case 16:
            benchmark_page(l, r);
            break;
        case 14:
            review(l, d, r);
            break;
        case 12:
            dictionary(l);
            break;
        }
    l->addStretch();
    viewport->setWidget(page);
}
// A cache belongs to one open, immutable data set. Only these UI parameters can change.
Results compute(Data d, Data prior, Results previous, const std::shared_ptr<std::atomic<bool>> &cancel) {
    QElapsedTimer elapsed;
    elapsed.start();
    auto r = std::make_shared<Output>();
    const bool cached = prior && previous;
    auto calculate = [&](QString name, bool reuse, QString &failure, auto &target, auto job) {
        if (cancel->load())
            return;
        const auto before = elapsed.elapsed();
        try {
            target = job(reuse);
            if (reuse)
                ++r->reused;
            r->diagnostics << name + (reuse ? " · из памяти"
                                            : QString(" · %1 мс").arg(elapsed.elapsed() - before));
        } catch (const std::exception &) {
            failure = name + " — расчёт недоступен. Проверьте цены, длину истории и параметры. Остальные "
                             "разделы доступны.";
            r->diagnostics << failure;
        }
    };
    calculate("Прогноз", cached && previous->forecast_error.isEmpty() && prior->bic == d->bic,
              r->forecast_error, r->f, [&](bool reuse) {
                  return reuse ? previous->f : forecast(d->assets[0], d->bic, 42, cancel.get());
              });
    if (d->assets.size() > 1)
        calculate("Совместные ряды",
                  cached && previous->market_error.isEmpty() && prior->window == d->window &&
                      prior->peer == d->peer,
                  r->market_error, r->m, [&](bool reuse) {
                      const auto cost = d->config.commission_rate +
                                        (d->config.spread_bps * .5 + d->config.slippage_bps) / 10000;
                      return reuse ? previous->m : markets(d->assets, d->window, cost, cancel.get(), d->peer);
                  });
    calculate("Правила",
              cached && previous->trial_error.isEmpty() && prior->stages == d->stages &&
                  prior->trail == d->trail && prior->omit == d->omit,
              r->trial_error, r->t, [&](bool reuse) {
                  return reuse ? previous->t
                               : trials(d->assets, d->config, d->stages, d->trail, d->omit, cancel.get(),
                                        d->contracts);
              });
    r->ms = elapsed.elapsed();
    return cancel->load() ? Results{} : r;
}
void studio(ResearchPanel *parent, Request request) {
    if (parent->findChild<QDialog *>("studyStudio"))
        return;
    if (request.contracts.empty()) {
        for (const auto &name : request.names) {
            request.contracts.push_back({name.toStdString(), 1, 0});
            request.fallback << name;
        }
    }
    auto *dialog = new QDialog(parent);
    dialog->setWindowTitle("Quant Price Live   /   Студия исследований");
    dialog->setObjectName("studyStudio");
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->resize(1190, 810);
    QString style = QStringLiteral(R"(
    QDialog#studyStudio,QDialog#studyStudio QWidget{background:#101c2b;color:#e3ebf5;font-size:14px}
    QDialog#studyStudio QLabel{background:transparent}
    QDialog#studyStudio QLabel[studioHeading="true"]{font-weight:600;font-size:19px;color:#62deca;padding-top:6px}
    QDialog#studyStudio QListWidget,QDialog#studyStudio QTableWidget,QDialog#studyStudio QScrollArea{border:1px solid #253d52;alternate-background-color:#17283b;border-radius:7px}
    QDialog#studyStudio QListWidget::item{padding:10px 9px}
    QDialog#studyStudio QListWidget::item:selected{background:#244858;color:#67f1db;border-left:3px solid #59e5c4}
    QDialog#studyStudio QHeaderView::section,QDialog#studyStudio QLineEdit,QDialog#studyStudio QComboBox,QDialog#studyStudio QAbstractSpinBox,QDialog#studyStudio QPushButton{background:#1b3148;color:#eff6fb;padding:6px;border:1px solid #36516a;border-radius:5px}
    QDialog#studyStudio QPushButton:hover{border-color:#62deca}
    QDialog#studyStudio QPushButton#runStudy{background:#66e0c4;color:#0d2731;font-weight:600}
    )");
    const int theme = parent->window()->property("workspaceTheme").toInt();
    if (theme == 1) {
        style.replace("#101c2b", "#f5f9fc")
            .replace("#e3ebf5", "#17354d")
            .replace("#17283b", "#e8f1f5")
            .replace("#253d52", "#b4c9d7")
            .replace("#244858", "#d9f3ec")
            .replace("#67f1db", "#075542")
            .replace("#1b3148", "#ffffff")
            .replace("#eff6fb", "#142f46")
            .replace("#36516a", "#96aec1")
            .replace("#62deca", "#11685a")
            .replace("#59e5c4", "#157b66");
    } else if (theme == 2) {
        style.replace("#101c2b", "#000000")
            .replace("#17283b", "#171717")
            .replace("#e3ebf5", "#ffffff")
            .replace("#62deca", "#ffed57")
            .replace("#36516a", "#ffffff")
            .replace("#253d52", "#ffffff");
        style += "QDialog#studyStudio QWidget:focus{border:2px solid #ffed57;}";
    }
    dialog->setStyleSheet(style);
    auto *root = new QVBoxLayout(dialog);
    root->setContentsMargins(18, 14, 18, 14);
    root->setSpacing(10);
    note(root,
         QString("Студия    /    %1     •     %2 свечей")
             .arg(request.names.join("   "))
             .arg(request.assets[0].size()),
         true);
    note(root, request.source + "    ·    Только учебное моделирование. Реальных поручений нет.");
    auto *form = new QGridLayout;
    auto *controls = new QWidget;
    controls->setLayout(form);
    root->addWidget(controls);
    form->setContentsMargins(0, 0, 0, 0);
    auto *score = new QComboBox;
    score->setObjectName("studioScore");
    score->addItems({"BIC", "AIC"});
    int col = 0;
    auto addControl = [&](QString label, QWidget *input) {
        form->addWidget(new QLabel(label), 0, col);
        form->addWidget(input, 1, col++);
        input->setAccessibleName(label);
    };
    addControl("Критерий", score);
    auto *peer = new QComboBox;
    peer->addItems(request.names.mid(1));
    if (peer->count())
        addControl("Пара с " + request.names[0], peer);
    else {
        peer->setParent(controls);
        peer->hide();
    }
    auto choice = [&](QString title, int value, int lo, int hi, QString suffix = QString{}) {
        auto *spin = new QSpinBox;
        spin->setRange(lo, hi);
        spin->setValue(value);
        spin->setSuffix(suffix);
        spin->setAccessibleName(title);
        addControl(title, spin);
        return spin;
    };
    auto *window = choice("Корреляция", 20, 3, 500);
    auto *stages = choice("Ступеней", 2, 1, 4);
    auto *trail = choice("Скользящий стоп", 3, 0, 50, " %");
    auto *omit = choice("Убрать лучших", 1, 0, 10);
    auto *run = new QPushButton("Применить");
    run->setObjectName("runStudy");
    form->addWidget(run, 1, col);
    auto *guided = new QPushButton("Маршрут для новичка");
    guided->setCheckable(true);
    auto *next = new QPushButton("Дальше  →");
    next->hide();
    auto *gate = new QCheckBox("Пропустить контроль торговых дней для этого эксперимента");
    const bool gaps = absences(request.assets[0], request.calendar) > 0;
    gate->setVisible(gaps);
    root->addWidget(gate);
    auto *split = new QSplitter(Qt::Horizontal);
    root->addWidget(split, 1);
    auto *menu = new QListWidget;
    menu->setObjectName("studioNav");
    menu->setAccessibleName("Разделы студии");
    menu->addItems(pages);
    menu->setMinimumWidth(178);
    auto *viewport = new QScrollArea;
    viewport->setWidgetResizable(true);
    split->addWidget(menu);
    split->addWidget(viewport);
    split->setStretchFactor(1, 1);
    split->setChildrenCollapsible(false);
    split->setSizes({210, 940});
    auto *footer = new QHBoxLayout;
    root->addLayout(footer);
    auto *status = new QLabel;
    status->setWordWrap(true);
    auto *close = new QPushButton("Закрыть   Esc");
    footer->addWidget(status, 1);
    auto *save = new QPushButton("Отчёт…");
    save->setToolTip("Сохранить сводку без исходных свечей в PDF, HTML или JSON");
    save->setEnabled(false);
    footer->addWidget(save);
    footer->addWidget(guided);
    footer->addWidget(next);
    footer->addWidget(close);
    QObject::connect(guided, &QPushButton::toggled, dialog, [=](bool on) {
        next->setVisible(on);
        controls->setVisible(!on);
        guided->setText(on ? "Все разделы" : "Маршрут для новичка");
        for (int i = 0; i < menu->count(); ++i)
            menu->item(i)->setHidden(on && !QList<int>{0, 2, 3, 4, 11, 12}.contains(i));
        menu->setCurrentRow(0);
    });
    QObject::connect(next, &QPushButton::clicked, dialog, [=] {
        const QList<int> route{0, 2, 3, 4, 11, 12};
        const auto i = route.indexOf(menu->currentRow());
        if (i + 1 < route.size())
            menu->setCurrentRow(route.at(i + 1));
        else
            guided->setChecked(false);
    });
    QObject::connect(close, &QPushButton::clicked, dialog, &QDialog::reject);
    auto *watcher = new QFutureWatcher<Results>(dialog);
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    QObject::connect(dialog, &QDialog::finished, dialog, [cancel](int) { cancel->store(true); });
    QObject::connect(dialog, &QObject::destroyed, [cancel] { cancel->store(true); });
    auto current = std::make_shared<Request>(std::move(request));
    auto data = std::make_shared<Data>();
    auto result = std::make_shared<Results>();
    QObject::connect(save, &QPushButton::clicked, dialog, [=] {
        if (!*data || !*result || watcher->isRunning())
            return;
        auto *pick = new QFileDialog(dialog, "Сохранить сводку без исходных свечей");
        pick->setAttribute(Qt::WA_DeleteOnClose);
        pick->setAcceptMode(QFileDialog::AcceptSave);
        pick->setFileMode(QFileDialog::AnyFile);
        pick->setNameFilters({"PDF (*.pdf)", "HTML (*.html)", "JSON (*.json)"});
        pick->setDefaultSuffix("pdf");
        pick->selectFile("QuantStudio");
        QObject::connect(pick, &QFileDialog::filterSelected, pick, [pick](const QString &filter) {
            pick->setDefaultSuffix(filter.startsWith("JSON")   ? "json"
                                   : filter.startsWith("HTML") ? "html"
                                                               : "pdf");
        });
        QObject::connect(pick, &QFileDialog::fileSelected, dialog,
                         [status, snapshot = *data, output = *result](const QString &path) {
                             status->setText(
                                 write_report(path, *snapshot, *output)
                                     ? "Сводка сохранена."
                                     : "Не удалось записать сводку. Проверьте тип файла и права.");
                         });
        pick->open();
    });
    QObject::connect(menu, &QListWidget::currentRowChanged, dialog, [=](int index) {
        if (*result && !cancel->load())
            render_page(viewport, index, *data, *result);
    });
    QObject::connect(watcher, &QFutureWatcher<Results>::finished, dialog, [=] {
        if (cancel->load())
            return;
        guided->setEnabled(true);
        controls->setEnabled(true);
        gate->setEnabled(true);
        close->setText("Закрыть   Esc");
        const auto ready = watcher->result();
        if (!ready) {
            status->setText("Отменено");
            return;
        }
        *result = ready;
        save->setEnabled(true);
        dialog->setProperty("studioReused", ready->reused);
        const auto &d = **data;
        status->setText(QString("%1 мс   ·   %2   ·   окно %3   ·   ступеней %4   ·   стоп %5   ·   "
                                "из памяти %6   ·   F11 на графике")
                            .arg(ready->ms)
                            .arg(d.bic ? "BIC" : "AIC")
                            .arg(d.window)
                            .arg(d.stages)
                            .arg(pct(d.trail))
                            .arg(ready->reused));
        status->setToolTip(ready->diagnostics.join("\n"));
        menu->setEnabled(true);
        if (menu->currentRow() < 0)
            menu->setCurrentRow(0);
        else
            render_page(viewport, menu->currentRow(), *data, *result);
        dialog->setProperty("studioReady", true);
    });
    QObject::connect(run, &QPushButton::clicked, dialog, [=] {
        if (watcher->isRunning() || cancel->load())
            return;
        if (gaps && !gate->isChecked()) {
            status->setText("В календаре есть торговые даты без свечей. Проверьте историю или явно разрешите "
                            "расчёт с пропусками.");
            return;
        }
        save->setEnabled(false);
        guided->setEnabled(false);
        controls->setEnabled(false);
        menu->setEnabled(false);
        gate->setEnabled(false);
        dialog->setProperty("studioReady", false);
        close->setText("Отменить и закрыть");
        status->setText("Считаем модели и повторные прогоны в фоне…");
        delete viewport->takeWidget();
        Data prior = *data;
        Results previous = *result;
        current->peer = std::max(1, peer->currentIndex() + 1);
        current->bic = score->currentIndex() == 0;
        current->stages = stages->value();
        current->window = window->value();
        current->omit = omit->value();
        current->trail = trail->value() * .01;
        *data = std::make_shared<const Request>(*current);
        watcher->setFuture(QtConcurrent::task([snapshot = *data, cancel, prior, previous] {
                               return compute(snapshot, prior, previous, cancel);
                           })
                               .withPriority(1)
                               .spawn());
    });
    dialog->open();
    run->click();
}
} // namespace
void ResearchPanel::open_studio_demo() {
    auto series = demo_data(false);
    Request d;
    d.source = "ДЕМО  ·  синтетические цены трёх акций, условные даты";
    d.names = {"SBER", "GAZP", "LKOH"};
    for (const auto &name : d.names)
        d.assets.emplace_back(std::move(series.at(name)));
    studio(this, std::move(d));
}
void ResearchPanel::open_studio() {
    if (!result_current_ || !last_result_.snapshot || source_dirty_ || worker_->isRunning() || loading_) {
        status_->setText(
            "Сначала нажмите «Рассчитать» на выбранных данных. Для знакомства нажмите «ДЕМО студии».");
        return;
    }
    const auto &snapshot = *last_result_.snapshot;
    if (snapshot.bars.size() < 50) {
        status_->setText("Для студии нужно хотя бы 50 доступных закрытых свечей.");
        return;
    }
    Request d;
    d.source = last_result_.source;
    d.config = snapshot.config;
    d.names.append(selected_->currentText());
    d.assets.push_back(snapshot.bars);
    if (!synthetic_ && !local_project_ && !calendar_loading_)
        d.calendar = calendar_days_;
    if (last_result_.has_holdout)
        d.source += "   ·   Финальный участок уже открыт. Независимость утрачена.";
    for (auto &kv : data_) {
        if (d.assets.size() >= 6 || kv.first == d.names.front())
            continue;
        History bars;
        for (auto &b : kv.second)
            if (b.time >= snapshot.bars.front().time && b.end <= snapshot.bars.back().end)
                bars.push_back(b);
        if (bars.size() >= 3) {
            d.names.append(kv.first);
            d.assets.push_back(std::move(bars));
        }
    }
    d.contracts.push_back({d.names[0].toStdString(), d.config.lot, d.config.tick_size});
    for (int k = 1; k < d.names.size(); ++k) {
        Contract c{d.names[k].toStdString(), 1, 0};
        if (!synthetic_ && !local_project_)
            for (const auto &item : catalog_.instruments())
                if (item.symbol == d.names[k] && item.lot_size > 0 && item.tick_size > 0)
                    c = {item.symbol.toStdString(), item.lot_size, item.tick_size};
        if (!c.tick)
            d.fallback << d.names[k];
        d.contracts.push_back(c);
    }
    studio(this, std::move(d));
}
} // namespace live
