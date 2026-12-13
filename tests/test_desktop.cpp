#include "main_window.hpp"
#include "studio_data.hpp"
#include "visual_chart.hpp"
#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDockWidget>
#include <QFile>
#include <QJsonDocument>
#include <QMouseEvent>
#include <QTemporaryDir>
#include <cmath>
#include <iostream>
#ifdef Q_OS_WIN
#include <QDir>
#endif
int main(int argc, char **argv) {
#ifdef Q_OS_WIN
    qputenv("QT_QPA_FONTDIR", QDir(qEnvironmentVariable("SystemRoot")).filePath("Fonts").toLocal8Bit());
#endif
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QTemporaryDir folder;
    if (!folder.isValid())
        return 1;
    app.setProperty("historyCacheDirectory", folder.filePath("private"));
    live::MainWindow root(true);
    root.show();
    for (int theme : {1, 2, 0}) {
        root.setProperty("workspaceTheme", theme);
        auto *studio = root.findChild<QPushButton *>("startDemo");
        if (!studio)
            return 20;
        auto *lab = root.findChild<live::ResearchPanel *>();
        if (!lab)
            return 21;
        lab->open_studio_demo();
        auto *preview = root.findChild<QDialog *>("studyStudio");
        if (!preview || preview->grab().isNull())
            return 22;
        preview->reject();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
    auto *button = root.findChild<QPushButton *>("dashboardButton");
    if (!button)
        return 2;
    button->click();
    button->click();
    auto boards = root.findChildren<QMainWindow *>("workspaceDashboard");
    if (boards.size() != 1 || boards.front()->findChildren<QDockWidget *>().size() != 4)
        return 3;
    for (auto size : {QSize(1024, 600), QSize(1366, 768), QSize(1920, 1080)}) {
        boards.front()->resize(size);
        app.processEvents();
        if (boards.front()->grab().isNull())
            return 4;
    }
    boards.front()->close();
    auto *reference = root.findChild<QPushButton *>("openReference");
    if (!reference)
        return 16;
    reference->click();
    auto *market = root.findChild<QDialog *>("marketReference");
    if (!market)
        return 17;
    auto *resource = market->findChild<QComboBox *>();
    if (!resource || resource->count() != 4)
        return 18;
    for (int i = 0; i < 4; ++i) {
        resource->setCurrentIndex(i);
        if (market->grab().isNull())
            return 19;
    }
    market->close();
    live::VisualChart chart;
    QVector<live::Candle> bars;
    for (int i = 0; i < 5000; ++i) {
        const double price = 100 + std::sin(i * .3);
        bars.append({1000000LL + i * 60000, price, price + 2, price - 1, price + .3, double(5000 + i)});
    }
    chart.set_candles(bars, "ДЕМО", "Только проверка");
    chart.show();
    chart.full_screen();
    app.processEvents();
    auto *dialog = chart.findChild<QDialog *>("expandedChart");
    if (!dialog)
        return 5;
    auto *expanded = dialog->findChild<live::VisualChart *>();
    auto *mode = dialog->findChild<QComboBox *>("chartTool");
    if (!expanded || !mode)
        return 6;
    for (auto *toggle : dialog->findChildren<QCheckBox *>())
        toggle->setChecked(true);
    app.processEvents();
    for (int i = 0; i <= 6; ++i) {
        mode->setCurrentIndex(i);
        for (auto type : {QEvent::MouseButtonPress, QEvent::MouseMove, QEvent::MouseButtonRelease}) {
            QPointF p = type == QEvent::MouseButtonPress ? QPointF(136, 125) : QPointF(302, 176);
            QMouseEvent event(type, p, p, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(expanded, &event);
            app.processEvents();
        }
    }
    if (!expanded->export_chart(folder.filePath("chart.png")) ||
        expanded->export_chart(folder.filePath("bad.exe")))
        return 7;
#ifdef QUANT_CHART_SVG
    if (!expanded->export_chart(folder.filePath("chart.svg")))
        return 8;
    QFile svg(folder.filePath("chart.svg"));
    if (!svg.open(QIODevice::ReadOnly) || !svg.readAll().contains("<svg"))
        return 9;
#endif
    dialog->reject();
    using namespace live::studio_data;
    Request d;
    d.source = "ДЕМО <script>unsafe</script>";
    d.assets = {{{1000, 2000, 120.123456, 121, 120, 120.123456}}};
    d.names = {"DEMO"};
    Output results;
    results.trial_error = "Ошибка правил";
    for (auto ext : {"html", "json", "pdf"}) {
        const auto path = folder.filePath(QString("result.") + ext);
        if (!write_report(path, d, results))
            return 10;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            return 11;
        const auto body = f.readAll();
        if (body.contains("120.123456"))
            return 12;
        if (path.endsWith(".html") && (body.contains("<script>") || !body.contains("&lt;script&gt;")))
            return 13;
        if (path.endsWith(".json") &&
            QJsonDocument::fromJson(body).object()["schema"].toString() != "qpl.summary.1")
            return 14;
        if (path.endsWith(".pdf") && !body.startsWith("%PDF-"))
            return 15;
    }
    std::cout << "Dashboard, chart interaction and aggregate reports passed\n";
}
