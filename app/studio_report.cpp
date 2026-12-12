#include "studio_data.hpp"
#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPdfWriter>
#include <QSaveFile>
#include <QTextDocument>
#include <QTimeZone>
#include <cmath>

namespace live::studio_data {
namespace {
QString n(double x) {
    return std::isfinite(x) ? QString::number(x, 'f', 3) : QStringLiteral("—");
}
QString percent(double x) {
    return n(100 * x) + " %";
}
} // namespace
QStringList interpret(const Request &d, const Output &r) {
    QStringList out;
    for (const auto &error : {r.trial_error, r.market_error, r.forecast_error})
        if (!error.isEmpty())
            out << error;
    if (r.t.comparison.size() >= 4) {
        const auto &model = r.t.comparison[0].metrics;
        const auto &hold = r.t.comparison[1].metrics;
        out << QString("Разница с удержанием за весь период составила %1 п.п. Максимальная просадка правил "
                       "%2, удержания %3.")
                   .arg(n(100 * (model.total_return - hold.total_return)), percent(model.max_drawdown),
                        percent(hold.max_drawdown));
        if (!model.closed_trades)
            out << "Нет закрытых сделок. Проверьте условия входа, размер лота и доступный капитал.";
        if (r.t.excluded) {
            out << QString("Без %1 лучших входов результат меняется с %2 до %3. Входы выбраны задним числом. "
                           "Это проверка зависимости от редких удач.")
                       .arg(r.t.excluded)
                       .arg(percent(model.total_return), percent(r.t.comparison[3].metrics.total_return));
        }
        if (model.total_return < 0)
            out << QString("Убыточный прогон. Комиссии %1, отклонение цен исполнения %2. Откройте «Сделки на "
                           "свечах» и сопоставьте причины выходов.")
                       .arg(n(model.fees), n(model.execution_cost));
    }
    if (!r.f.candidates.empty()) {
        const auto &best = r.f.candidates.front();
        double naive = 0;
        const auto &bars = d.assets.front();
        if (r.f.training && r.f.training < bars.size()) {
            for (auto i = r.f.training; i < bars.size(); ++i)
                naive += std::abs(bars[i].close - bars[i - 1].close);
            naive /= double(bars.size() - r.f.training);
            out << QString("Ошибка MAE на последних %1 свечах — %2 у выбранной ARIMA и %3 у прогноза "
                           "«повторить предыдущее закрытие». %4")
                       .arg(bars.size() - r.f.training)
                       .arg(n(best.mae), n(naive),
                            best.mae < naive ? "Модель точнее только на этой выборке."
                                             : "На этом отрезке усложнение прогноза не снизило ошибку.");
        }
    }
    if (d.assets.size() > 1)
        out << QString("Общих доходностей в корзине %1, в паре %2 и %3 — %4. Пропуски не заполнялись.")
                   .arg(r.m.observations)
                   .arg(d.names[0], d.names[d.peer])
                   .arg(r.m.pair_observations);
    if (d.calendar.empty())
        out << "Сверка торговых дней недоступна. Промежутки между свечами могут включать пропуски.";
    if (!d.fallback.empty())
        out << "Условные параметры лота и шага цены для " + d.fallback.join(", ") + ".";
    out << "Проверьте устойчивость на следующем независимом отрезке. Повторный подбор по результатам "
           "проверки даёт завышенную оценку.";
    return out;
}
bool write_report(const QString &path, const Request &d, const Output &r) {
    const auto suffix = QFileInfo(path).suffix().toLower();
    if (suffix != "pdf" && suffix != "html" && suffix != "json")
        return false;
    const auto source = d.source;
    const auto title = "Quant Price Live " + QCoreApplication::applicationVersion() + " / Студия";
    const auto &bars = d.assets.front();
    const auto from =
        QDateTime::fromMSecsSinceEpoch(bars.front().time, QTimeZone::utc()).toString(Qt::ISODate);
    const auto to = QDateTime::fromMSecsSinceEpoch(bars.back().end, QTimeZone::utc()).toString(Qt::ISODate);
    const QString settings =
        QString("%1 · %2 свечей · %3 — %4 (UTC) · %5 · окно %6 · ступеней %7 · стоп %8 · исключить %9")
            .arg(d.names.join(", "))
            .arg(bars.size())
            .arg(from, to, d.bic ? "BIC" : "AIC")
            .arg(d.window)
            .arg(d.stages)
            .arg(percent(d.trail))
            .arg(d.omit);
    QString html = "<!doctype html><html lang='ru'><meta charset='utf-8'><title>" + title.toHtmlEscaped() +
                   "</title><style>body{font:11pt "
                   "sans-serif;color:#18304a;max-width:920px;margin:auto;padding:24px}h1,h2{color:#11695b}th{"
                   "background:#e0f5ee}td,th{padding:5px;text-align:left}</style><h1>" +
                   title.toHtmlEscaped() + "</h1><p>" + source.toHtmlEscaped() +
                   " · Учебный эксперимент</p><p>" + settings.toHtmlEscaped() +
                   "</p><h2>Сравнение после "
                   "издержек</h2><table><tr><th>Сценарий</th><th>Итог</th><th>Просадка</th><th>Сделок</"
                   "th><th>Сборы</th></tr>";
    QJsonArray scenarios;
    for (const auto &s : r.t.comparison) {
        const auto &m = s.metrics;
        const auto name = QString::fromStdString(s.name);
        scenarios.append(QJsonObject{{"scenario", name},
                                     {"return", m.total_return},
                                     {"drawdown", m.max_drawdown},
                                     {"closed_trades", m.closed_trades},
                                     {"fees", m.fees},
                                     {"execution_cost", m.execution_cost},
                                     {"turnover", m.turnover},
                                     {"sharpe", m.sharpe},
                                     {"sortino", m.sortino},
                                     {"calmar", m.calmar}});
        html += "<tr><td>" + name.toHtmlEscaped() + "</td><td>" + percent(m.total_return) + "</td><td>" +
                percent(m.max_drawdown) + "</td><td>" + QString::number(m.closed_trades) + "</td><td>" +
                n(m.fees) + "</td></tr>";
    }
    html += "</table><h2>Что проверить</h2>";
    auto notes = interpret(d, r);
    for (const auto &line : notes)
        html += "<p>" + line.toHtmlEscaped() + "</p>";
    html += "<p>Расчёты по закрытым свечам. Исторические результаты не гарантируют доходность.</p></html>";
    QJsonObject summary{{"schema", "qpl.summary.1"}, {"version", QCoreApplication::applicationVersion()},
                        {"source", source},          {"settings", settings},
                        {"start_utc", from},         {"end_utc_exclusive", to},
                        {"bars", int(bars.size())},  {"symbols", QJsonArray::fromStringList(d.names)},
                        {"scenarios", scenarios},    {"interpretation", QJsonArray::fromStringList(notes)}};
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    if (suffix == "pdf") {
        QPdfWriter pdf(&file);
        pdf.setResolution(144);
        pdf.setTitle(title);
        QTextDocument doc;
        doc.setHtml(html);
        doc.print(&pdf);
    } else {
        const auto bytes = suffix == "html" ? html.toUtf8() : QJsonDocument(summary).toJson();
        if (file.write(bytes) != bytes.size())
            return false;
    }
    return file.pos() > 0 && file.commit();
}
} // namespace live::studio_data
