#include "quote_parser.hpp"
#include "research_panel.hpp"
#include "ui_helpers.hpp"
#include <QCoreApplication>
#include <QEventLoop>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimeZone>
#include <QToolButton>
#include <QUrlQuery>
namespace live {
namespace {
QString time_text(qint64 ms) {
    return QDateTime::fromMSecsSinceEpoch(ms).toUTC().toString("dd.MM.yyyy HH:mm 'UTC'");
}
QLabel *paragraph(const QString &text) {
    auto *l = new QLabel(text);
    l->setTextFormat(Qt::PlainText);
    l->setWordWrap(true);
    return l;
}
} // namespace
void ResearchPanel::begin_history_load(bool force) {
    cancel_work();
    force_history_ = force;
    reuse_history_ = false;
    data_.clear();
    history_origins_.clear();
    result_current_ = false;
    diagnostics_.clear();
    selected_->clear();
    try {
        requested_ = parse_symbols(symbols_->text());
        if (requested_.size() > 6)
            throw std::invalid_argument("six");
    } catch (...) {
        status_->setText(QStringLiteral("Введите от 1 до 6 тикеров."));
        return;
    }
    synthetic_ = false;
    local_project_ = false;
    loading_ = true;
    load_->setEnabled(false);
    period_->setEnabled(false);
    request_index_ = 0;
    history_queue_active_ = true;
    history_queue_retried_ = false;
    history_queue_results_.clear();
    for (qsizetype i = 0; i < requested_.size(); ++i)
        history_queue_results_ << QStringLiteral("в очереди");
    history_queue_preset_ = period_->currentIndex();
    const auto today = QDateTime::currentDateTimeUtc().toTimeZone(QTimeZone("Europe/Moscow")).date();
    const int days = history_queue_preset_ == 0 ? 90 : history_queue_preset_ == 1 ? 365 : 7;
    history_queue_from_ = custom_dates_->isChecked() ? from_->date() : today.addDays(-days);
    history_queue_till_ = custom_dates_->isChecked() ? till_->date() : today;
    update_history_queue();
    refresh_history_manager();
    update_journey();
    load_next();
}
void ResearchPanel::prepare_history_set(const QString &symbol, QDate from, QDate till, int interval) {
    cancel_work();
    const QSignalBlocker a(symbols_), b(period_), c(custom_dates_), d(from_), e(till_);
    symbols_->setText(symbol);
    period_->setCurrentIndex(interval == 60 ? 2 : 1);
    custom_dates_->setChecked(true);
    from_->setDate(from);
    till_->setDate(till);
    for (auto *w : {from_, till_}) {
        w->setEnabled(true);
        for (auto *form : data_page_->findChildren<QFormLayout *>()) {
            int row = -1;
            QFormLayout::ItemRole role;
            form->getWidgetPosition(w, &row, &role);
            if (row >= 0)
                form->setRowVisible(row, true);
        }
    }
    data_.clear();
    history_origins_.clear();
    diagnostics_.clear();
    selected_->clear();
    result_current_ = false;
    synthetic_ = false;
    local_project_ = false;
    source_dirty_ = false;
    history_queue_results_.clear();
    update_history_queue();
    requested_ = QStringList{symbol};
    request_index_ = 0;
    loading_ = true;
    force_history_ = false;
    reuse_history_ = true;
    load_->setEnabled(false);
    period_->setEnabled(false);
    update_journey();
}
void ResearchPanel::setup_history_manager() {
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->addWidget(paragraph(QStringLiteral(
        "Выберите набор и откройте его без сети. RAM — последний принятый набор в памяти, архив — "
        "его прежняя редакция. Дисковые наборы появятся после включения кэша.")));
    history_sets_ = new QComboBox;
    history_sets_->setAccessibleName(QStringLiteral("Каталог наборов истории"));
    history_sets_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    layout->addWidget(history_sets_);
    history_details_ = paragraph({});
    layout->addWidget(history_details_);
    auto *row = new QHBoxLayout;
    history_restore_ = new QPushButton(QStringLiteral("Открыть выбранный набор без сети"));
    history_refresh_ = new QPushButton(QStringLiteral("Перепроверить весь период"));
    row->addWidget(history_restore_);
    row->addWidget(history_refresh_);
    layout->addLayout(row);
    disk_save_ = new QPushButton(QStringLiteral("Сохранить выбранный RAM-набор на диск"));
    layout->addWidget(disk_save_);
    auto *archive_buttons = new QHBoxLayout;
    history_archive_remove_ = new QPushButton(QStringLiteral("Удалить выбранную редакцию"));
    history_archive_clear_ = new QPushButton(QStringLiteral("Очистить весь архив RAM"));
    archive_buttons->addWidget(history_archive_remove_);
    archive_buttons->addWidget(history_archive_clear_);
    layout->addLayout(archive_buttons);
    auto *clear = new QPushButton(QStringLiteral("Очистить RAM и контрольную точку"));
    layout->addWidget(clear);
    connect(history_archive_remove_, &QPushButton::clicked, this, [this] {
        const auto choice = selected_history();
        if (choice && choice->info.archived)
            loader_.remove_revision(choice->info.key, choice->info.revision);
    });
    connect(history_archive_clear_, &QPushButton::clicked, &loader_, &MarketHistory::clear_archive);
    auto *extend_row = new QHBoxLayout;
    history_extend_till_ =
        new QDateEdit(QDateTime::currentDateTimeUtc().toTimeZone(QTimeZone("Europe/Moscow")).date());
    history_extend_till_->setCalendarPopup(true);
    history_extend_till_->setDisplayFormat("dd.MM.yyyy");
    history_extend_till_->setMinimumDate(QDate(1990, 1, 1));
    history_extend_till_->setMaximumDate(history_extend_till_->date());
    history_extend_till_->setAccessibleName(QStringLiteral("Догрузить по дату включительно"));
    history_extend_ = new QPushButton(QStringLiteral("Догрузить более поздние даты"));
    extend_row->addWidget(history_extend_till_);
    extend_row->addWidget(history_extend_);
    layout->addLayout(extend_row);
    auto *prepend_row = new QHBoxLayout;
    history_prepend_from_ = new QDateEdit(QDate(2020, 1, 1));
    history_prepend_from_->setCalendarPopup(true);
    history_prepend_from_->setDisplayFormat("dd.MM.yyyy");
    history_prepend_from_->setMinimumDate(QDate(1990, 1, 1));
    history_prepend_from_->setMaximumDate(history_extend_till_->date());
    history_prepend_from_->setAccessibleName(QStringLiteral("Догрузить с даты включительно"));
    history_prepend_ = new QPushButton(QStringLiteral("Догрузить более ранние даты"));
    prepend_row->addWidget(history_prepend_from_);
    prepend_row->addWidget(history_prepend_);
    layout->addLayout(prepend_row);
    layout->addWidget(
        paragraph(QStringLiteral("Выберите полный набор и дату за одной из его границ (общий период до 20 "
                                 "лет). "
                                 "При догрузке начала проверяется пересечение у левой границы, при "
                                 "догрузке хвоста — у правой. "
                                 "Остальные свечи берутся из RAM без перепроверки. Изменение пересечения "
                                 "или превышение лимита "
                                 "объединения запускает полную загрузку расширенного периода. "
                                 "Внутренние пропуски этим не заполняются; для глубокой проверки "
                                 "используйте полную перепроверку.")));
    auto *repair_form = new QFormLayout;
    history_recheck_from_ = new QDateEdit(QDate(2024, 1, 1));
    history_recheck_till_ = new QDateEdit(QDate(2024, 1, 1));
    for (auto *date : {history_recheck_from_, history_recheck_till_}) {
        date->setCalendarPopup(true);
        date->setDisplayFormat("dd.MM.yyyy");
        date->setDateRange(QDate(1990, 1, 1), history_extend_till_->date());
    }
    history_recheck_from_->setAccessibleName(QStringLiteral("Начало перепроверяемого участка"));
    history_recheck_till_->setAccessibleName(QStringLiteral("Конец перепроверяемого участка"));
    repair_form->addRow(QStringLiteral("Участок с даты"), history_recheck_from_);
    repair_form->addRow(QStringLiteral("По дату включительно"), history_recheck_till_);
    layout->addLayout(repair_form);
    history_recheck_ = new QPushButton(QStringLiteral("Перепроверить участок внутри набора"));
    layout->addWidget(history_recheck_);
    layout->addWidget(paragraph(QStringLiteral(
        "Укажите даты строго внутри полного набора. В участке принимаются добавления, исправления и "
        "удаления свечей из ISS. С обеих сторон проверяются ближайшие опорные дни. Если они изменились, "
        "загружается весь период. Свечи вне сетевого диапазона берутся из RAM без перепроверки. "
        "Выходные не считаются ошибкой автоматически; отсутствующие свечи не выдумываются.")));
    history_checkpoint_ = paragraph({});
    layout->addWidget(history_checkpoint_);
    history_resume_ = new QPushButton(QStringLiteral("Продолжить незавершённый набор"));
    auto *discard = new QPushButton(QStringLiteral("Удалить контрольную точку"));
    layout->addWidget(history_resume_);
    layout->addWidget(discard);
    layout->addWidget(paragraph(QStringLiteral("Возобновление проверяет последнюю принятую страницу. При "
                                               "её изменении весь период "
                                               "загружается заново. "
                                               "Более ранние страницы при продолжении не "
                                               "перепроверяются. Ответы ISS не являются "
                                               "атомарным снимком биржи; для полной перепроверки "
                                               "используйте отдельную кнопку. "
                                               "Открытие/продолжение заменяет исследовательский набор "
                                               "одной акцией; готовые наборы "
                                               "остаются в RAM-кэше. "
                                               "Очистка кэша не удаляет уже показанные результаты; для "
                                               "этого есть общая очистка "
                                               "приватных данных.")));
    setup_disk_cache(layout);
    auto *fold = ui::fold(QStringLiteral("Менеджер истории"), page);
    fold->findChild<QToolButton *>()->setObjectName("historyManagerToggle");
    data_layout_->addWidget(fold);
    connect(&loader_, &MarketHistory::history_changed, this, &ResearchPanel::refresh_history_manager);
    connect(&loader_, &MarketHistory::state_message, this, [this](const QString &message) {
        if (loading_)
            status_->setText(message);
    });
    connect(history_sets_, &QComboBox::currentIndexChanged, this, [this] { refresh_history_manager(); });
    connect(history_restore_, &QPushButton::clicked, this, [this] {
        const auto choice = selected_history();
        if (!choice)
            return;
        if (!choice->file.isEmpty()) {
            disk_operation(2);
            return;
        }
        const auto &info = choice->info;
        prepare_history_set(info.symbol, info.from, info.till, info.interval);
        const bool opened = info.archived ? loader_.restore_revision(info.key, info.revision)
                                          : loader_.restore(info.key);
        if (!opened && loading_) {
            loading_ = false;
            load_->setEnabled(true);
            period_->setEnabled(true);
        }
        refresh_history_manager();
    });
    connect(history_refresh_, &QPushButton::clicked, this, [this] {
        const auto key = history_sets_->currentData().toString();
        for (const auto &info : loader_.datasets())
            if (info.key == key) {
                prepare_history_set(info.symbol, info.from, info.till, info.interval);
                begin_history_load(true);
                return;
            }
    });
    connect(history_extend_till_, &QDateEdit::dateChanged, this, [this] { refresh_history_manager(); });
    connect(history_extend_, &QPushButton::clicked, this, [this] {
        const auto key = history_sets_->currentData().toString();
        const auto till = history_extend_till_->date();
        for (const auto &info : loader_.datasets())
            if (info.key == key) {
                prepare_history_set(info.symbol, info.from, till, info.interval);
                if (!loader_.extend(key, till) && loading_) {
                    loading_ = false;
                    load_->setEnabled(true);
                    period_->setEnabled(true);
                }
                refresh_history_manager();
                return;
            }
    });
    connect(history_prepend_from_, &QDateEdit::dateChanged, this, [this] { refresh_history_manager(); });
    connect(history_prepend_, &QPushButton::clicked, this, [this] {
        const auto key = history_sets_->currentData().toString();
        const auto from = history_prepend_from_->date();
        for (const auto &info : loader_.datasets())
            if (info.key == key) {
                prepare_history_set(info.symbol, from, info.till, info.interval);
                if (!loader_.prepend(key, from) && loading_) {
                    loading_ = false;
                    load_->setEnabled(true);
                    period_->setEnabled(true);
                }
                refresh_history_manager();
                return;
            }
    });
    for (auto *date : {history_recheck_from_, history_recheck_till_})
        connect(date, &QDateEdit::dateChanged, this, [this] { refresh_history_manager(); });
    connect(history_recheck_, &QPushButton::clicked, this, [this] {
        const auto key = history_sets_->currentData().toString();
        const auto from = history_recheck_from_->date(), till = history_recheck_till_->date();
        for (const auto &info : loader_.datasets())
            if (info.key == key) {
                prepare_history_set(info.symbol, info.from, info.till, info.interval);
                if (!loader_.recheck(key, from, till) && loading_) {
                    loading_ = false;
                    load_->setEnabled(true);
                    period_->setEnabled(true);
                }
                refresh_history_manager();
                return;
            }
    });
    connect(history_resume_, &QPushButton::clicked, this, [this] {
        const auto c = loader_.checkpoint();
        if (!c.available) {
            refresh_history_manager();
            return;
        }
        prepare_history_set(c.symbol, c.from, c.till, c.interval);
        if (!loader_.resume() && loading_) {
            loading_ = false;
            load_->setEnabled(true);
            period_->setEnabled(true);
        }
        refresh_history_manager();
    });
    connect(clear, &QPushButton::clicked, this, [this] {
        cancel_work();
        loader_.clear();
        refresh_history_manager();
    });
    connect(discard, &QPushButton::clicked, this, [this] {
        cancel_work();
        loader_.discard_checkpoint();
        refresh_history_manager();
    });
    refresh_history_manager();
}
QString ResearchPanel::HistoryChoice::id() const {
    if (!file.isEmpty())
        return QStringLiteral("disk:") + file;
    if (info.archived)
        return QStringLiteral("archive:") + info.key + ":" + QString::number(info.revision);
    return info.key;
}
std::optional<ResearchPanel::HistoryChoice> ResearchPanel::selected_history() const {
    const int index = history_sets_->currentIndex();
    if (index < 0 || index >= history_choices_.size())
        return std::nullopt;
    return history_choices_[index];
}
void ResearchPanel::refresh_history_manager() {
    if (!history_sets_)
        return;
    const auto id = history_sets_->currentData().toString();
    const QSignalBlocker blocker(history_sets_);
    history_sets_->clear();
    history_choices_.clear();
    const auto sets = loader_.datasets();
    for (const auto &info : sets)
        history_choices_.push_back({info, {}});
    bool has_archive = false;
    for (const auto &info : sets)
        for (const auto &archived : loader_.archived_datasets(info.key)) {
            has_archive = true;
            history_choices_.push_back({archived, {}});
        }
    if (disk_enabled_ && disk_enabled_->isChecked())
        for (const auto &item : disk_catalog_.items)
            history_choices_.push_back({item.info, item.file});
    for (const auto &choice : history_choices_) {
        const auto &info = choice.info;
        const auto source = choice.is_ram() ? QStringLiteral("RAM")
                          : info.archived ? QStringLiteral("Архив RAM") : QStringLiteral("Диск");
        history_sets_->addItem(QStringLiteral("%1 · %2 · %3—%4 · %5 · %6 свечей · ред. %7")
                                   .arg(source, info.symbol, info.from.toString(Qt::ISODate),
                                        info.till.toString(Qt::ISODate),
                                        info.interval == 60 ? QStringLiteral("H1") : QStringLiteral("D1"))
                                   .arg(info.bars).arg(info.revision), choice.id());
    }
    if (const int index = history_sets_->findData(id); index >= 0)
        history_sets_->setCurrentIndex(index);
    const auto choice = selected_history();
    const auto info = choice ? choice->info : HistorySetInfo{};
    const bool ram = choice && choice->is_ram();
    if (choice) {
        history_details_->setText(
            QStringLiteral("Собрано %1 → %2. SHA-256 %3\n%4. %5%6")
                .arg(time_text(info.started_ms), time_text(info.fetched_ms), info.sha256,
                     info.comparable ? ((info.extended || info.rechecked)
                                            ? QStringLiteral("К выбранной базе: +%1 / изменено "
                                                             "%2 / удалено %3")
                                            : QStringLiteral("К предыдущему набору: +%1 / "
                                                             "изменено %2 / удалено %3"))
                                           .arg(info.added)
                                           .arg(info.changed)
                                           .arg(info.removed)
                                     : QStringLiteral("Предыдущего набора для сравнения нет"),
                     info.resumed ? QStringLiteral("Есть возобновлённые страницы; прежние "
                                                   "страницы не перепроверялись целиком. ")
                                  : QString(),
                     info.limited ? QStringLiteral("Лимит 5000: период может быть неполным.") : QString()));
        const auto fetched = QDateTime::fromMSecsSinceEpoch(info.fetched_ms);
        const auto seconds = fetched.secsTo(QDateTime::currentDateTimeUtc());
        const auto age = seconds < 0 ? QStringLiteral("время получения позже системного")
                       : seconds < 3600 ? QStringLiteral("%1 мин с получения").arg(seconds / 60)
                       : seconds < 86400 ? QStringLiteral("%1 ч с получения").arg(seconds / 3600)
                       : QStringLiteral("%1 дн с получения").arg(seconds / 86400);
        QString source = ram ? QStringLiteral("RAM · свечи MOEX ISS с задержкой")
                       : info.archived ? QStringLiteral("Архив RAM · прежняя редакция")
                                       : QStringLiteral("Диск · локальная копия");
        history_details_->setText(source + QStringLiteral(" · ") + age + "\n" + history_details_->text());
    } else
        history_details_->setText(QStringLiteral("Загрузите свечи MOEX или включите дисковый кэш."));
    if (choice && !info.revised_times.isEmpty()) {
        QStringList changes;
        for (auto time : info.revised_times)
            changes << QDateTime::fromMSecsSinceEpoch(time, QTimeZone("Europe/Moscow"))
                           .toString("dd.MM.yyyy HH:mm");
        history_details_->setText(history_details_->text() +
            QStringLiteral("\nИзменившиеся свечи МСК (до 8 первых) — ") + changes.join(", "));
    }
    if (choice && (info.extended || info.rechecked))
        history_details_->setText(
            history_details_->text() +
            QStringLiteral("\nПроверка %1 от ред. %2: %3 свечей из RAM без "
                           "перепроверки; сеть %4—%5.")
                .arg(info.rechecked
                         ? QStringLiteral("участка")
                         : (info.prepended ? QStringLiteral("начала") : QStringLiteral("хвоста")))
                .arg(info.base_revision)
                .arg(info.reused_bars)
                .arg(info.checked_from.toString(Qt::ISODate),
                     info.checked_till.toString(Qt::ISODate)));
    if (ram && history_recheck_from_->property("baseKey").toString() != info.key) {
        const QSignalBlocker a(history_recheck_from_), b(history_recheck_till_);
        history_recheck_from_->setProperty("baseKey", info.key);
        const auto middle = info.from.addDays(info.from.daysTo(info.till) / 2);
        history_recheck_from_->setDate(middle);
        history_recheck_till_->setDate(middle);
    }
    const QSignalBlocker date_blocker(history_extend_till_);
    history_extend_till_->setMaximumDate(
        QDateTime::currentDateTimeUtc().toTimeZone(QTimeZone("Europe/Moscow")).date());
    const auto c = loader_.checkpoint();
    history_checkpoint_->setText(
        c.available ? QStringLiteral("Пауза: %1 • %2—%3 • %4 свечей; следующий start=%5. "
                                     "Сохранено %6.")
                          .arg(c.symbol, c.from.toString(Qt::ISODate), c.till.toString(Qt::ISODate))
                          .arg(c.bars)
                          .arg(c.next_offset)
                          .arg(time_text(c.saved_ms))
                    : QStringLiteral("Действующей контрольной точки нет. Она появляется "
                                     "после полной принятой страницы."));
    if (c.available && c.extending)
        history_checkpoint_->setText(
            history_checkpoint_->text() +
            QStringLiteral(" Частичная загрузка: счётчик относится только к сетевой части."));
    const bool idle = !loading_ && !loader_.busy() && !disk_busy_ &&
                      (!worker_ || !worker_->isRunning());
    history_sets_->setEnabled(idle && choice.has_value());
    history_restore_->setEnabled(idle && choice.has_value());
    history_refresh_->setEnabled(idle && ram);
    history_resume_->setEnabled(idle && c.available);
    history_archive_remove_->setEnabled(idle && choice && info.archived);
    history_archive_clear_->setEnabled(idle && has_archive);
    for (auto *date : {history_extend_till_, history_prepend_from_, history_recheck_from_, history_recheck_till_})
        date->setEnabled(idle && ram && !info.limited);
    history_recheck_->setEnabled(idle && ram && !info.limited &&
                                 history_recheck_from_->date() > info.from &&
                                 history_recheck_till_->date() < info.till &&
                                 history_recheck_from_->date() <= history_recheck_till_->date());
    history_prepend_->setEnabled(idle && ram && !info.limited &&
                                 history_prepend_from_->date() < info.from &&
                                 history_prepend_from_->date().daysTo(info.till) <= 7305);
    history_extend_->setEnabled(idle && ram && !info.limited &&
                                history_extend_till_->date() > info.till &&
                                info.from.daysTo(history_extend_till_->date()) <= 7305);
    refresh_disk_controls();
}
bool ResearchPanel::history_manager_test() {
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost))
        return false;
    int requests = 0;
    bool corrected = false;
    int calendar_requests = 0;
    QStringList queue_requests;
    bool exercise_queue = false;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        while (auto *socket = server.nextPendingConnection()) {
            auto bytes = std::make_shared<QByteArray>();
            auto done = std::make_shared<bool>(false);
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket, bytes, done] {
                bytes->append(socket->readAll());
                if (*done || !bytes->contains("\r\n\r\n"))
                    return;
                *done = true;
                QJsonArray rows;
                const auto path = QString::fromLatin1(bytes->split(' ').value(1));
                const QUrlQuery query(QUrl{path});
                auto respond = [socket](const QByteArray &status, const QByteArray &headers,
                                       const QByteArray &body) {
                    socket->write("HTTP/1.1 " + status + "\r\nContent-Length: " +
                                  QByteArray::number(body.size()) + "\r\n" + headers +
                                  "Connection: close\r\n\r\n" + body);
                    socket->disconnectFromHost();
                };
                if (path.startsWith("/calendar?")) {
                    ++calendar_requests;
                    if (query.queryItemValue("start") == "0")
                        rows.append(QJsonArray{query.queryItemValue("from"), 1});
                    else if (query.queryItemValue("start") == "1") {
                        rows.append(QJsonArray{"2024-02-10", 0});
                        rows.append(QJsonArray{"2024-02-11", 1});
                        rows.append(QJsonArray{"2024-02-12", QJsonValue::Null});
                    }
                    respond("200 OK", {}, QJsonDocument(QJsonObject{{"off_days", QJsonObject{
                        {"columns", QJsonArray{"tradedate", "is_traded"}}, {"data", rows}}}}).toJson());
                    return;
                }
                ++requests;
                if (exercise_queue) {
                    queue_requests << QUrl(path).path().section('/', 1, 1);
                    if (path.startsWith("/GAZP/")) {
                        respond("503 Service Unavailable", {}, "{}");
                        return;
                    }
                    if (path.startsWith("/LKOH/")) {
                        respond("429 Too Many Requests", "Retry-After: 7\r\n", "{}");
                        return;
                    }
                }
                const auto from = QDate::fromString(query.queryItemValue("from"), Qt::ISODate),
                           till = QDate::fromString(query.queryItemValue("till"), Qt::ISODate);
                for (int i = -2; i < 42; ++i) {
                    const auto date =
                        i < 40 ? QDate(2024, 1, 1).addDays(i) : QDate(2024, 3, 2).addDays(i - 40);
                    if (date >= from && date <= till)
                        rows.append(QJsonArray{date.toString("yyyy-MM-dd") + " 00:00:00", 100, 101, 99,
                                               corrected && date == QDate(2024, 1, 11) ? 101 : 100, 10});
                }
                const auto body =
                    QJsonDocument(
                        QJsonObject{{"candles", QJsonObject{{"columns", QJsonArray{"begin", "open", "high",
                                                                                   "low", "close", "volume"}},
                                                            {"data", rows}}}})
                        .toJson();
                respond("200 OK", {}, body);
            });
        }
    });
    ResearchPanel temporary(nullptr, QUrl(QString("http://127.0.0.1:%1/").arg(server.serverPort())));
    temporary.navigate_to(2);
    if (temporary.next_->text() != QStringLiteral("Выбрать данные →") || !temporary.next_->isEnabled())
        return false;
    temporary.next_->click();
    if (temporary.tabs_->currentIndex() != 6 || !temporary.next_->isHidden())
        return false;
    QEventLoop loop;
    connect(&temporary.loader_, &MarketHistory::loaded, &loop, &QEventLoop::quit);
    temporary.loader_.load_range("SBER", QDate(2024, 1, 1), QDate(2024, 3, 1), 24);
    QTimer::singleShot(5000, &loop, &QEventLoop::quit);
    loop.exec();
    if (temporary.loader_.busy() || requests != 1 || temporary.history_sets_->count() != 1 ||
        !temporary.history_restore_->isEnabled())
        return false;
    temporary.history_restore_->click();
    if (requests != 1 || temporary.data_.size() != 1 || temporary.selected_bars().size() != 40 ||
        !temporary.history_origins_.value("SBER").contains("RAM"))
        return false;
    temporary.history_extend_till_->setDate(QDate(2024, 4, 1));
    if (!temporary.history_extend_->isEnabled())
        return false;
    QEventLoop extension_loop;
    connect(&temporary.loader_, &MarketHistory::loaded, &extension_loop, &QEventLoop::quit);
    temporary.history_extend_->click();
    QTimer::singleShot(5000, &extension_loop, &QEventLoop::quit);
    extension_loop.exec();
    if (temporary.loader_.busy() || requests != 2 || temporary.selected_bars().size() != 42 ||
        !temporary.loader_.current_info().extended || temporary.loader_.current_info().reused_bars != 38 ||
        temporary.history_sets_->currentData().toString() != temporary.loader_.current_info().key ||
        temporary.till_->date() != QDate(2024, 4, 1))
        return false;
    temporary.history_prepend_from_->setDate(QDate(2024, 1, 1));
    if (temporary.history_prepend_->isEnabled())
        return false;
    temporary.history_prepend_from_->setDate(QDate(2023, 12, 1));
    if (!temporary.history_prepend_->isEnabled())
        return false;
    QEventLoop prepend_loop;
    connect(&temporary.loader_, &MarketHistory::loaded, &prepend_loop, &QEventLoop::quit);
    temporary.history_prepend_->click();
    QTimer::singleShot(5000, &prepend_loop, &QEventLoop::quit);
    prepend_loop.exec();
    const auto earlier = temporary.loader_.current_info();
    if (temporary.loader_.busy() || requests != 3 || temporary.selected_bars().size() != 44 ||
        !earlier.prepended || earlier.reused_bars != 40 ||
        temporary.history_sets_->currentData().toString() != earlier.key ||
        temporary.from_->date() != QDate(2023, 12, 1) || temporary.till_->date() != QDate(2024, 4, 1) ||
        !temporary.history_origins_.value("SBER").contains(QStringLiteral("начала")))
        return false;
    temporary.history_recheck_from_->setDate(QDate(2024, 1, 10));
    temporary.history_recheck_till_->setDate(QDate(2024, 1, 12));
    if (!temporary.history_recheck_->isEnabled())
        return false;
    corrected = true;
    QEventLoop recheck_loop;
    connect(&temporary.loader_, &MarketHistory::loaded, &recheck_loop, &QEventLoop::quit);
    temporary.history_recheck_->click();
    QTimer::singleShot(5000, &recheck_loop, &QEventLoop::quit);
    recheck_loop.exec();
    const auto repaired = temporary.loader_.current_info();
    if (temporary.loader_.busy() || requests != 4 || temporary.selected_bars().size() != 44 ||
        !repaired.rechecked || repaired.changed != 1 || repaired.revised_times.size() != 1 ||
        repaired.reused_bars != 39 ||
        temporary.from_->date() != QDate(2023, 12, 1) || temporary.till_->date() != QDate(2024, 4, 1) ||
        !temporary.history_origins_.value("SBER").contains(QStringLiteral("участка")))
        return false;
    const auto entries = temporary.loader_.archived_datasets(repaired.key);
    if (entries.size() != 1)
        return false;
    const auto archived_row = temporary.history_sets_->findData(HistoryChoice{entries.front(), {}}.id());
    if (archived_row < 0)
        return false;
    temporary.history_sets_->setCurrentIndex(archived_row);
    if (!temporary.history_restore_->isEnabled() || temporary.history_refresh_->isEnabled() ||
        temporary.history_extend_->isEnabled())
        return false;
    temporary.history_restore_->click();
    if (requests != 4 || !temporary.loader_.current_info().archived ||
        temporary.loader_.current_info().revision != earlier.revision ||
        !temporary.history_origins_.value("SBER").contains(QStringLiteral("АРХИВ")) ||
        !temporary.history_archive_remove_->isEnabled())
        return false;
    temporary.history_sets_->setCurrentIndex(temporary.history_sets_->findData(repaired.key));
    temporary.history_restore_->click();
    if (requests != 4 || temporary.loader_.current_info().archived ||
        temporary.loader_.current_info().revision != repaired.revision)
        return false;
    auto wait_for = [this](auto condition) {
        QEventLoop wait;
        QTimer poll;
        connect(&poll, &QTimer::timeout, &wait, [&] {
            if (condition())
                wait.quit();
        });
        poll.start(10);
        QTimer::singleShot(5000, &wait, &QEventLoop::quit);
        wait.exec();
        return condition();
    };
    temporary.calendar_url_ = QUrl(QString("http://127.0.0.1:%1/calendar").arg(server.serverPort()));
    temporary.calendar_check_->click();
    if (!wait_for([&] { return !temporary.calendar_loading_; }) || calendar_requests != 3 ||
        !temporary.calendar_status_->text().contains("2024-02-11") ||
        temporary.calendar_status_->text().contains("2024-02-10") ||
        !temporary.calendar_status_->text().contains(QStringLiteral("Неторговых: 1")) ||
        !temporary.calendar_status_->text().contains(QStringLiteral("Торговых дней без свечей: 1"))) {
        qWarning("Calendar fixture: %d requests", calendar_requests);
        qWarning("%s", qPrintable(temporary.calendar_status_->text()));
        return false;
    }
    // Cross-year history must not silently lose all dates before January of the final year.
    const auto original_calendar_bars = temporary.data_.begin()->second;
    auto cross_year = original_calendar_bars;
    cross_year.front().time = QDateTime(QDate(2023, 12, 28), QTime(0, 0), QTimeZone("Europe/Moscow")).toMSecsSinceEpoch();
    temporary.data_.begin()->second = cross_year;
    temporary.calendar_check_->click();
    if (!wait_for([&] { return !temporary.calendar_loading_; }) || calendar_requests != 6 ||
        temporary.calendar_from_ != QDate(2023, 12, 29) ||
        !temporary.calendar_status_->text().contains("2023-12-29"))
        return false;
    temporary.data_.begin()->second = original_calendar_bars;
    if (!temporary.disk_cache_test() || requests != 4)
        return false;
    const bool cleared = temporary.loader_.datasets().isEmpty() &&
                         !temporary.loader_.checkpoint().available && temporary.history_sets_->count() == 0 &&
                         temporary.history_origins_.isEmpty();
    if (!cleared)
        return false;
    exercise_queue = true;
    temporary.symbols_->setText("SBER, GAZP, LKOH, VTBR");
    temporary.begin_history_load(true);
    if (!wait_for([&] { return temporary.history_queue_retried_; }) ||
        queue_requests != QStringList{"SBER", "GAZP", "LKOH"} ||
        temporary.loader_.retry_delay_ms() <= 0 ||
        !temporary.history_queue_results_.value(1).contains(QStringLiteral("ошибка"))) {
        qWarning("History queue fixture: %s", qPrintable(queue_requests.join(", ")));
        return false;
    }
    temporary.cancel_button_->click();
    if (temporary.loading_ || temporary.selected_->count() != 1 || temporary.selected_->currentText() != "SBER" ||
        temporary.history_queue_results_.value(3) != QStringLiteral("отменено"))
        return false;
    tabs_->setCurrentIndex(6);
    if (auto *button = findChild<QToolButton *>("historyManagerToggle"))
        button->setChecked(true);
    if (auto *button = findChild<QToolButton *>("historyDiskToggle"))
        button->setChecked(true);
    if (auto *scroll = qobject_cast<QScrollArea *>(tabs_->widget(6))) {
        scroll->widget()->layout()->activate();
        scroll->ensureWidgetVisible(history_sets_, 0, 60);
    }
    return true;
}
} // namespace live
