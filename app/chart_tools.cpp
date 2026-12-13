#include "visual_chart.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QFileDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSaveFile>
#include <QShortcut>
#include <QVBoxLayout>
#ifdef QUANT_CHART_SVG
#include <QSvgGenerator>
#endif
#include <algorithm>
#include <cmath>

namespace live {
void VisualChart::refresh() {
    hover_.clear();
    valid_ = false;
    update();
}
void VisualChart::switch_candles(bool heikin) {
    if (heikin && raw_.isEmpty()) {
        raw_ = bars_;
        for (int i = 0; i < bars_.size(); ++i) {
            const auto &v = raw_.at(i);
            auto &b = bars_[i];
            b.close = (v.open + v.close + v.low + v.high) * .25;
            b.open = i ? (bars_[i - 1].open + bars_[i - 1].close) * .5 : (v.open + v.close) * .5;
            b.high = std::max({v.high, b.close, b.open});
            b.low = std::min({v.low, b.close, b.open});
        }
    } else if (!heikin && !raw_.isEmpty()) {
        bars_.swap(raw_);
        raw_.clear();
    }
    refresh();
}
QPointF VisualChart::anchor(QPointF p) const {
    const auto x = (p.x() - price_area_.left()) / std::max(1., price_area_.width());
    const auto y = std::clamp((price_area_.bottom() - p.y()) / std::max(1., price_area_.height()), 0., 1.);
    const double level = ymin_ + (ymax_ - ymin_) * y;
    return {double(begin_ + std::clamp(int(x * shown_), 0, std::max(0, shown_ - 1))),
            std::max(1e-12, logarithmic_ ? std::exp(level) : level)};
}
void VisualChart::draw_marks(QPainter &p) {
    p.save();
    p.setClipRect(price_area_);
    p.setPen(QPen(QColor("#f8d070"), 1.5));
    p.setBrush(Qt::NoBrush);
    auto screen = [&](QPointF a) {
        auto level = logarithmic_ ? std::log(a.y()) : a.y();
        const auto y = std::clamp((level - ymin_) / (ymax_ - ymin_), -100., 100.);
        return QPointF(price_area_.left() + (a.x() - begin_ + .5) * price_area_.width() / shown_,
                       price_area_.bottom() - y * price_area_.height());
    };
    for (const auto &m : marks_) {
        auto a = screen(m.a), b = screen(m.b);
        if (m.type == 6) {
            const double half = price_area_.height() * .05;
            p.drawLine(a - QPointF(0, half), b - QPointF(0, half));
            p.drawLine(a + QPointF(0, half), b + QPointF(0, half));
            p.save();
            p.setPen(QPen(QColor("#f8d070"), 1, Qt::DashLine));
            p.drawLine(a, b);
            p.restore();
        } else if (m.type == 2) {
            p.drawLine(QPointF(price_area_.left(), a.y()), QPointF(price_area_.right(), a.y()));
            p.drawText(QPointF(price_area_.left() + 5, a.y() - 4), QString::number(m.a.y(), 'g', 7));
        } else if (m.type == 3) {
            p.drawRect(QRectF(a, b).normalized());
        } else if (m.type == 4) {
            for (double f : {0., .236, .382, .5, .618, .786, 1.}) {
                const double price = m.a.y() + f * (m.b.y() - m.a.y());
                const double y = screen({0, price}).y();
                p.drawLine(QPointF(a.x(), y), QPointF(b.x(), y));
                p.drawText(QPointF(std::min(a.x(), b.x()) + 4, y - 3),
                           QString("%1 % · %2").arg(f * 100).arg(price, 0, 'g', 7));
            }
        } else {
            p.drawLine(a, b);
            if (m.type == 5) {
                const auto span = std::abs(bars_[int(m.b.x())].time_ms - bars_[int(m.a.x())].time_ms);
                p.drawText(QPointF(std::min(a.x(), b.x()) + 4, std::min(a.y(), b.y()) - 6),
                           QString("%1 % · %2 свечей · %3 ч")
                               .arg((m.b.y() / m.a.y() - 1) * 100, 0, 'f', 2)
                               .arg(std::abs(int(m.b.x() - m.a.x())))
                               .arg(span / 3600000., 0, 'f', 2));
            }
        }
    }
    p.restore();
}
bool VisualChart::store_marks(const QString &path, bool load) {
    // Fingerprint the unmodified series. No symbol, title, token or candle is written to the file.
    QCryptographicHash key(QCryptographicHash::Sha256);
    for (const auto &bar : raw_.isEmpty() ? bars_ : raw_) {
        key.addData(QByteArray::number(bar.time_ms) + "/" + QByteArray::number(bar.close, 'g', 17) + "\n");
    }
    const auto id = QString::fromLatin1(key.result().toHex());
    if (load) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly) || file.size() > 65536)
            return false;
        const auto data = QJsonDocument::fromJson(file.read(65537)).object();
        if (data["schema"].toString() != "qpl.marks.1" || data["series"].toString() != id ||
            !data["marks"].isArray())
            return false;
        const auto values = data["marks"].toArray();
        if (values.size() > 100)
            return false;
        QVector<Mark> candidate;
        for (const auto &item : values) {
            const auto v = item.toArray();
            if (v.size() != 5 || v[0].toInt() < 1 || v[0].toInt() > 6)
                return false;
            for (int index : {1, 3})
                if (v[index].toInt(-1) < 0 || v[index].toInt() >= bars_.size() ||
                    !(v[index + 1].toDouble() > 0 && v[index + 1].toDouble() <= 1e14))
                    return false;
            candidate.append(
                Mark{v[0].toInt(), {v[1].toDouble(), v[2].toDouble()}, {v[3].toDouble(), v[4].toDouble()}});
        }
        marks_ = candidate;
        redone_.clear();
        refresh();
        return true;
    }
    QJsonArray values;
    for (const auto &m : marks_)
        values.append(QJsonArray{m.type, m.a.x(), m.a.y(), m.b.x(), m.b.y()});
    const auto data = QJsonDocument(QJsonObject{{"schema", "qpl.marks.1"}, {"series", id}, {"marks", values}})
                          .toJson(QJsonDocument::Compact);
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}
bool VisualChart::export_chart(const QString &path) {
    const auto ext = QFileInfo(path).suffix().toLower();
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    if (ext == "png") {
        if (!valid_)
            rebuild();
        if (!cache_.save(&file, "PNG"))
            return false;
#ifdef QUANT_CHART_SVG
    } else if (ext == "svg") {
        QSvgGenerator svg;
        svg.setOutputDevice(&file);
        svg.setSize(size());
        svg.setViewBox(rect());
        QPainter p(&svg);
        if (!p.isActive())
            return false;
        p.fillRect(rect(), QColor("#101c2b"));
        draw_chart(p);
        if (!p.end())
            return false;
#endif
    } else
        return false;
    return file.pos() > 0 && file.commit();
}
void VisualChart::add_tools(QVBoxLayout *layout) {
    auto *row = new QHBoxLayout;
    layout->addLayout(row);
    auto *status = new QLabel;
    status->setWordWrap(true);
    layout->addWidget(status);
    auto button = [&](QString label, auto fn) {
        auto *b = new QPushButton(label);
        row->addWidget(b);
        connect(b, &QPushButton::clicked, this, fn);
        return b;
    };
    auto choose = [this](bool read, QString suffix) {
        QFileDialog dialog(this, read ? "Открыть разметку" : "Сохранить на компьютере");
        dialog.setAcceptMode(read ? QFileDialog::AcceptOpen : QFileDialog::AcceptSave);
        dialog.setFileMode(read ? QFileDialog::ExistingFile : QFileDialog::AnyFile);
        dialog.setDefaultSuffix(suffix);
        dialog.setNameFilter("Quant (*." + suffix + ")");
        return dialog.exec() == QDialog::Accepted ? dialog.selectedFiles().value(0) : QString{};
    };
    if (!bars_.isEmpty()) {
        status->setText("Потяните свечи для прокрутки. Колесо меняет масштаб. Выберите инструмент и "
                        "протяните от начала до конца. До 100 отметок.");
        auto *mode = new QComboBox;
        mode->setObjectName("chartTool");
        mode->setAccessibleName("Режим мыши");
        mode->addItems(
            {"Прокрутка", "Линия", "Уровень", "Прямоугольник", "Фибоначчи", "Линейка", "Канал ±5 % высоты"});
        row->addWidget(mode);
        connect(mode, &QComboBox::currentIndexChanged, this, [this](int i) {
            tool_ = i;
            setCursor(i ? Qt::CrossCursor : Qt::ArrowCursor);
        });
        auto undo = [this] {
            if (!marks_.isEmpty()) {
                redone_.append(marks_.takeLast());
                refresh();
            }
        };
        auto redo = [this] {
            if (!redone_.isEmpty()) {
                marks_.append(redone_.takeLast());
                refresh();
            }
        };
        button("Отменить", undo)->setShortcut(QKeySequence::Undo);
        button("Повторить", redo)->setShortcut(QKeySequence::Redo);
        auto toggle = [&](QString text, QString help, auto fn) {
            auto *box = new QCheckBox(text);
            box->setToolTip(help);
            row->addWidget(box);
            connect(box, &QCheckBox::toggled, this, fn);
        };
        toggle("Лог", "Логарифмическая шкала цен", [this](bool x) {
            logarithmic_ = x;
            refresh();
        });
        toggle("Профиль", "Объём всей свечи относится к её закрытию. 24 диапазона видимого участка.",
               [this](bool x) {
                   profile_ = x;
                   refresh();
               });
        toggle("Heikin-Ashi",
               "Синтетические свечи только для просмотра. Исполнения остаются на исходных ценах.",
               [this](bool x) { switch_candles(x); });
        row = new QHBoxLayout;
        layout->addLayout(row);
        for (bool read : {false, true})
            button(read ? "Открыть разметку" : "Сохранить разметку", [=] {
                const auto path = choose(read, "json");
                if (!path.isEmpty())
                    status->setText(store_marks(path, read) ? "Разметка готова."
                                                            : "Ошибка файла или выбран другой ряд.");
            });
    } else
        status->setText("Колесо меняет масштаб линии. Двойной щелчок возвращает полный диапазон.");
    button("Сбросить масштаб", [this] { reset_view(); });
    auto export_button = [&](QString format) {
        button(format.toUpper(), [=] {
            const auto path = choose(false, format);
            if (!path.isEmpty())
                status->setText(export_chart(path) ? "График сохранён."
                                                   : "Ошибка сохранения. Проверьте расширение и права.");
        });
    };
    export_button("png");
#ifdef QUANT_CHART_SVG
    export_button("svg");
#endif
    row->addStretch();
}
} // namespace live
