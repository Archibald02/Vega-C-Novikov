#pragma once
#include <QJsonDocument>
#include <QStringList>
#include <QUrl>
#include <QVector>
class QWidget;
namespace live {
/** Only documented read-only public ISS resources. No user-supplied endpoints. */
enum class Reference { Dividends, Splits, Government, Funds };
struct ReferenceData {
    QStringList labels;
    QVector<QStringList> rows;
    bool valid = false;
};
QUrl reference_url(Reference kind, const QString &symbol);
ReferenceData parse_reference(Reference kind, const QJsonDocument &doc);
/** A standalone reference window. Opening it never causes a network request. */
void open_reference(QWidget *parent);
} // namespace live
