#include "market_reference.hpp"
#include "json_http.hpp"
#include <QComboBox>
#include <QDate>
#include <QDesktopServices>
#include <QDialog>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QTableWidget>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <memory>

namespace live {
namespace {
struct Resource {
    QString path, block;
    QStringList keys, labels;
};
Resource resource(Reference kind) {
    switch (kind) {
    case Reference::Dividends:
        return {"securities/%1/dividends.json",
                "dividends",
                {"secid", "registryclosedate", "value", "currencyid"},
                {"Бумага", "Дата реестра", "На акцию", "Валюта"}};
    case Reference::Splits:
        return {"statistics/engines/stock/splits.json",
                "splits",
                {"secid", "tradedate", "before", "after"},
                {"Бумага", "Дата", "До", "После"}};
    case Reference::Government:
        return {"engines/stock/markets/bonds/boards/TQOB/securities.json",
                "securities",
                {"SECID", "SHORTNAME", "MATDATE", "COUPONVALUE", "NEXTCOUPON", "FACEUNIT"},
                {"Код", "Название", "Погашение", "Купон", "След. дата", "Валюта"}};
    case Reference::Funds:
        return {"engines/stock/markets/shares/boards/TQTF/securities.json",
                "securities",
                {"SECID", "SHORTNAME", "LOTSIZE", "MINSTEP", "CURRENCYID"},
                {"Код", "Название", "Лот", "Шаг", "Валюта"}};
    }
    return {};
}
bool symbol_ok(const QString &symbol) {
    static const QRegularExpression valid("^[A-Z0-9][A-Z0-9._-]{0,23}$");
    return valid.match(symbol).hasMatch();
}
} // namespace
QUrl reference_url(Reference kind, const QString &symbol) {
    auto spec = resource(kind);
    if (spec.path.isEmpty())
        return {};
    if (kind == Reference::Dividends) {
        if (!symbol_ok(symbol))
            return {};
        spec.path = spec.path.arg(symbol);
    }
    QUrl url("https://iss.moex.com/iss/" + spec.path);
    QUrlQuery q;
    q.addQueryItem("iss.meta", "off");
    q.addQueryItem("iss.only", spec.block);
    q.addQueryItem(spec.block + ".columns", spec.keys.join(','));
    url.setQuery(q);
    return url;
}
ReferenceData parse_reference(Reference kind, const QJsonDocument &doc) {
    const auto spec = resource(kind);
    const auto block = doc.object()[spec.block].toObject();
    if (spec.keys.isEmpty() || !block["data"].isArray() || !block["columns"].isArray())
        return {};
    const auto columns = block["columns"].toArray(), rows = block["data"].toArray();
    if (columns.size() > 64 || rows.size() > 2000)
        return {};
    QStringList keys;
    for (const auto &entry : columns) {
        const auto key = entry.toString().toUpper();
        if (key.isEmpty() || keys.contains(key))
            return {};
        keys.append(key);
    }
    for (const auto &k : spec.keys)
        if (!keys.contains(k.toUpper()))
            return {};
    ReferenceData data{spec.labels, {}, true};
    for (const auto &element : rows) {
        auto fields = element.toArray();
        if (fields.size() != columns.size())
            return {};
        QStringList values;
        for (const auto &k : spec.keys) {
            const auto key = k.toUpper();
            const auto v = fields.at(keys.indexOf(key));
            if (v.isNull() && key != "SECID" && key != "REGISTRYCLOSEDATE" && key != "TRADEDATE" &&
                key != "BEFORE" && key != "AFTER" && key != "VALUE") {
                values << "—";
                continue;
            }
            if (v.isString()) {
                const auto text = v.toString();
                if (text.isEmpty() || text.size() > 120 || text.contains('\n') || text.contains('\r'))
                    return {};
                if (key == "SECID" && !symbol_ok(text))
                    return {};
                if ((key.endsWith("DATE") || key == "NEXTCOUPON") &&
                    !QDate::fromString(text, Qt::ISODate).isValid())
                    return {};
                if (key == "VALUE" || key == "BEFORE" || key == "AFTER" || key == "COUPONVALUE" ||
                    key == "LOTSIZE" || key == "MINSTEP")
                    return {};
                values << text;
            } else if (v.isDouble()) {
                if (key != "VALUE" && key != "BEFORE" && key != "AFTER" && key != "COUPONVALUE" &&
                    key != "LOTSIZE" && key != "MINSTEP")
                    return {};
                const auto number = v.toDouble();
                if (!std::isfinite(number) || number < 0 || number > 1e14 ||
                    (number == 0 && (key == "BEFORE" || key == "AFTER" || key == "LOTSIZE")))
                    return {};
                values << QString::number(number, 'g', 12);
            } else
                return {};
        }
        data.rows.append(values);
    }
    return data;
}
void open_reference(QWidget *parent) {
    if (auto *previous = parent->findChild<QDialog *>("marketReference")) {
        previous->raise();
        return;
    }
    auto *window = new QDialog(parent);
    window->setObjectName("marketReference");
    window->setWindowTitle("Справочник рынка  /  Quant Price Live");
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->resize(990, 660);
    auto *layout = new QVBoxLayout(window);
    auto note = [&](QString text) {
        auto *w = new QLabel(text);
        w->setTextFormat(Qt::PlainText);
        w->setWordWrap(true);
        layout->addWidget(w);
        return w;
    };
    note("MOEX ISS  ·  Возможна задержка. По кнопке загружается один ответ, он может быть неполным. "
         "Справочник работает отдельно от ДЕМО и не меняет ваши свечи.");
    auto *row = new QHBoxLayout;
    layout->addLayout(row);
    auto *type = new QComboBox;
    type->addItems({"Дивиденды", "Дробления", "Гособлигации TQOB", "Фонды TQTF"});
    auto *ticker = new QLineEdit("SBER");
    ticker->setMaxLength(24);
    ticker->setAccessibleName("Тикер для дивидендов");
    auto *run = new QPushButton("Запросить MOEX");
    auto *cancel = new QPushButton("Отменить");
    cancel->setEnabled(false);
    row->addWidget(type);
    row->addWidget(ticker);
    row->addWidget(run);
    row->addWidget(cancel);
    auto *hint =
        note("Дата реестра не определяет дату ценовой отсечки. Сверяйте выплату с сообщением эмитента.");
    auto *search = new QLineEdit;
    search->setPlaceholderText("Поиск по полученным строкам");
    layout->addWidget(search);
    auto *grid = new QTableWidget;
    grid->setEditTriggers(QAbstractItemView::NoEditTriggers);
    grid->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    grid->horizontalHeader()->setMinimumSectionSize(88);
    grid->setAlternatingRowColors(true);
    grid->setSelectionBehavior(QAbstractItemView::SelectRows);
    layout->addWidget(grid, 1);
    auto *status =
        note("Запрос ещё не отправлен. Для дивидендов на сервер передаётся только введённый тикер.");
    auto *network = new QNetworkAccessManager(window);
    auto pending = std::make_shared<QPointer<QNetworkReply>>();
    auto clear = [=] {
        grid->clear();
        grid->setRowCount(0);
        grid->setColumnCount(0);
        status->setText("Нажмите «Запросить MOEX» для выбранного раздела.");
        search->clear();
    };
    QObject::connect(type, &QComboBox::currentIndexChanged, window, [=](int index) {
        clear();
        ticker->setEnabled(index == 0);
        hint->setText(QStringList{
            "Дата реестра сама по себе не определяет дату ценовой отсечки.",
            "Проверьте дату вступления в силу перед применением коэффициента в студии.",
            "Купон — выплата на одну облигацию. Доходность к погашению требует цены и всего графика выплат.",
            "Это справочные параметры фондов. Лот и шаг цены могут меняться."}
                          .value(index));
    });
    QObject::connect(ticker, &QLineEdit::textEdited, window, clear);
    QObject::connect(search, &QLineEdit::textChanged, window, [grid](QString text) {
        for (int i = 0; i < grid->rowCount(); ++i) {
            bool match = false;
            for (int j = 0; j < grid->columnCount(); ++j)
                if (grid->item(i, j) && grid->item(i, j)->text().contains(text, Qt::CaseInsensitive))
                    match = true;
            grid->setRowHidden(i, !match);
        }
    });
    auto busy = [=](bool active) {
        type->setEnabled(!active);
        ticker->setEnabled(!active && type->currentIndex() == 0);
        run->setEnabled(!active);
        search->setEnabled(!active);
        cancel->setEnabled(active);
    };
    QObject::connect(cancel, &QPushButton::clicked, window, [pending] {
        if (*pending)
            (*pending)->abort();
    });
    QObject::connect(run, &QPushButton::clicked, window, [=] {
        if (*pending)
            return;
        clear();
        const auto kind = static_cast<Reference>(type->currentIndex());
        const auto symbol = ticker->text().trimmed().toUpper();
        const auto url = reference_url(kind, symbol);
        if (url.isEmpty()) {
            status->setText("Проверьте тикер. Например, SBER.");
            return;
        }
        busy(true);
        status->setText("Идёт запрос к iss.moex.com…");
        *pending = request_json(
            *network, QNetworkRequest(url), window,
            [=](const HttpResult &http) {
                *pending = nullptr;
                busy(false);
                if (!http.ok()) {
                    status->setText(http.status == 429 ? "Лимит MOEX. Повторите позже."
                                                       : http_error_text(http));
                    return;
                }
                const auto decoded = parse_reference(kind, http.document);
                if (!decoded.valid || (kind == Reference::Dividends &&
                                       std::any_of(decoded.rows.cbegin(), decoded.rows.cend(),
                                                   [&](const auto &r) { return r.front() != symbol; }))) {
                    status->setText("Ответ отклонён. Не совпали поля, типы или тикер.");
                    return;
                }
                grid->setSortingEnabled(false);
                grid->setColumnCount(int(decoded.labels.size()));
                grid->setHorizontalHeaderLabels(decoded.labels);
                grid->setRowCount(int(decoded.rows.size()));
                for (int i = 0; i < decoded.rows.size(); ++i)
                    for (int j = 0; j < decoded.labels.size(); ++j)
                        grid->setItem(i, j, new QTableWidgetItem(decoded.rows[i][j]));
                grid->setSortingEnabled(true);
                status->setText(
                    QString(
                        "Строк в ответе — %1. Каталог не сохраняется. Данные могут поступать с задержкой.")
                        .arg(decoded.rows.size()));
            },
            {}, {2 * 1024 * 1024, 15000});
    });
    auto *links = new QHBoxLayout;
    layout->addLayout(links);
    auto external = [&](QString name, QUrl url) {
        auto *btn = new QPushButton(name + " ↗");
        btn->setEnabled(!offline_mode());
        btn->setToolTip(url.toString());
        links->addWidget(btn);
        QObject::connect(btn, &QPushButton::clicked, window, [url, status] {
            if (!QDesktopServices::openUrl(url))
                status->setText("Не удалось открыть браузер.");
        });
    };
    external("Календарь Банка России", QUrl("https://www.cbr.ru/calendar"));
    external("Бескупонная кривая", QUrl("https://www.cbr.ru/hd_base/zcyc_params"));
    window->show();
}
} // namespace live
