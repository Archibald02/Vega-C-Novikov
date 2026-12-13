#include "instrument_catalog.hpp"
#include "main_window.hpp"
#include "research_panel.hpp"
#include <QFile>
#include <QApplication>
#include <QDialog>
#include <QThreadPool>
#include <algorithm>
#include <QDir>
#include <QFontDatabase>
#include <QFont>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>
#include <memory>
int main(int argc, char **argv) {
#ifdef Q_OS_WIN
    // The offscreen plugin uses FreeType rather than the native Windows font database.
    // Point it at system fonts for CI; normal desktop launches keep native font handling.
    if (qEnvironmentVariable("QT_QPA_PLATFORM").startsWith("offscreen") &&
        qEnvironmentVariableIsEmpty("QT_QPA_FONTDIR"))
        qputenv("QT_QPA_FONTDIR", QDir(qEnvironmentVariable("SystemRoot")).filePath("Fonts").toLocal8Bit());
#endif
    QApplication app(argc, argv);
#ifdef Q_OS_WIN
    if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
        const QDir fonts(QDir(qEnvironmentVariable("SystemRoot")).filePath("Fonts"));
        const int id = QFontDatabase::addApplicationFont(fonts.filePath("segoeui.ttf"));
        QFontDatabase::addApplicationFont(fonts.filePath("segoeuib.ttf"));
        if (id >= 0)
            app.setFont(QFont(QFontDatabase::applicationFontFamilies(id).value(0), 10));
    }
#endif
    QCoreApplication::setOrganizationName("QuantPriceLab");
    QCoreApplication::setApplicationName("QuantPriceLive");
    QCoreApplication::setApplicationVersion(QStringLiteral(QUANT_PRICE_LIVE_VERSION));
    QThreadPool::globalInstance()->setMaxThreadCount(std::clamp(QThread::idealThreadCount() / 2, 2, 4));
    const auto args = app.arguments();
    app.setProperty("qplOffline", args.contains("--offline"));
    if (args.contains("--studio-test")) {
        QTemporaryDir private_cache;
        if (!private_cache.isValid()) return 1;
        app.setProperty("historyCacheDirectory", private_cache.path());
        live::ResearchPanel panel;
        panel.open_studio_demo();
        QTimer timer;
        int page = 0;
        QObject::connect(&timer, &QTimer::timeout, &app, [&] {
            auto *dialog = panel.findChild<QDialog *>("studyStudio");
            if (!dialog || !dialog->property("studioReady").toBool()) return;
            auto *navigation = dialog->findChild<QListWidget *>("studioNav");
            if (!navigation || navigation->count() < 17) { app.exit(1); return; }
            if (page < navigation->count()) {
                navigation->setCurrentRow(page);
                if (page == 15) {
                    auto *batch = dialog->findChild<QPushButton *>("compareTemplates");
                    if (!batch) { app.exit(1); return; }
                    batch->click();
                }
                const int option = args.indexOf("--studio-shots");
                if (option > 0 && option + 1 < args.size()) {
                    const auto path = QDir(args[option + 1]).filePath(QString("studio-%1.png").arg(page));
                    if (!dialog->grab().save(path)) { app.exit(1); return; }
                }
                ++page;
            } else {
                auto *run = dialog->findChild<QPushButton *>("runStudy");
                auto *score = dialog->findChild<QComboBox *>("studioScore");
                if (!run || !score) { app.exit(1); return; }
                if (page == navigation->count()) {
                    ++page;
                    run->click();
                    return;
                }
                if (page == navigation->count()+1) {
                    if (dialog->property("studioReused").toInt() != 3) { app.exit(1); return; }
                    ++page;
                    score->setCurrentIndex(1);
                    run->click();
                    return;
                }
                if (dialog->property("studioReused").toInt() != 2) { app.exit(1); return; }
                timer.stop();
                panel.clear_private_state();
                app.exit(dialog->isVisible() ? 1 : 0);
            }
        });
        timer.start(70);
        QTimer::singleShot(45000, &app, [&] { app.exit(1); });
        return app.exec();
    }
    // Explicit offline tools create no main window and never start a data provider.
    if (args.contains("--verify-snapshot") || args.contains("--defense-example") || args.contains("--defense-test")) {
        const bool verify = args.contains("--verify-snapshot");
        const bool test = args.contains("--defense-test");
        const int index = args.indexOf(verify ? "--verify-snapshot" : test ? "--defense-test" : "--defense-example");
        if (index + (test ? 2 : 1) >= args.size()) return 2;
        QTemporaryDir cache;
        if (!cache.isValid()) return 1;
        app.setProperty("historyCacheDirectory", cache.filePath("history-cache"));
        if (!verify) {
            live::ResearchPanel example;
            if (test)
                return example.defense_package_test(args[index + 1], args[index + 2]) ? 0 : 1;
            return example.create_defense_example(args[index + 1]) ? 0 : 1;
        }
        QFile file(args[index + 1]);
        if (!file.open(QIODevice::ReadOnly) || file.size() > live::snapshot_byte_limit) return 1;
        try {
            std::atomic<bool> cancel{false};
            const auto result = live::verify_snapshot(file.read(live::snapshot_byte_limit + 1), cancel);
            std::printf("%s\n", result.toUtf8().constData());
            return result.startsWith(QStringLiteral("СОВПАЛО:")) ? 0 : 1;
        } catch (const std::exception &) { std::fprintf(stderr, "Invalid snapshot\n"); return 1; }
    }
    const bool online_lab = args.contains("--check-lab");
    const bool lab = args.contains("--lab-test");
    const bool soak = args.contains("--soak-test");
    const int duration_option = args.indexOf("--soak-minutes");
    const int soak_ms = duration_option < 0 ? 150000
        : std::clamp(args.value(duration_option + 1).toInt(), 3, 480) * 60000;
    const bool visuals = args.contains("--visuals-test"), privacy = args.contains("--privacy-test");
    const bool smoke = args.contains("--smoke-test"), moex = args.contains("--check-moex"),
               tools = args.contains("--tools-test"), stress = args.contains("--stress-test"),
               profile = args.contains("--profile");
    // Offline GUI checks never touch a real user's opt-in disk cache.
    std::unique_ptr<QTemporaryDir> test_cache;
    if (smoke || tools || stress || visuals || privacy || lab || soak || profile || online_lab || moex) {
        test_cache = std::make_unique<QTemporaryDir>();
        if (!test_cache->isValid()) return 1;
        app.setProperty("historyCacheDirectory", test_cache->filePath("history-cache"));
    }
    if (args.contains("--check-catalog")) {
        live::InstrumentCatalog catalog;
        QObject::connect(&catalog, &live::InstrumentCatalog::updated, &app, [&] {
            std::printf("Catalog online check: %lld instruments\n",
                        static_cast<long long>(catalog.instruments().size()));
            app.exit(catalog.instruments().isEmpty() ? 1 : 0);
        });
        QObject::connect(&catalog, &live::InstrumentCatalog::failed, &app, [&](const QString &) {
            std::printf("Catalog online check: FAIL\n");
            app.exit(1);
        });
        catalog.load(true);
        QTimer::singleShot(20000, &app, [&] { app.exit(1); });
        return app.exec();
    }
    if (args.contains("--check-long-history")) {
        live::MarketHistory history;
        QObject::connect(&history, &live::MarketHistory::loaded, &app,
                         [&](const QString &, int, const QVector<live::Candle> &bars, bool) {
                             std::printf("Paginated public history: %lld bars; %s\n",
                                         static_cast<long long>(bars.size()),
                                         bars.size() > 500 ? "PASS" : "FAIL");
                             app.exit(bars.size() > 500 ? 0 : 1);
                         });
        QObject::connect(&history, &live::MarketHistory::failed, &app, [&](const QString &e) {
            std::printf("Paginated public history: FAIL (%s)\n", e.toUtf8().constData());
            app.exit(1);
        });
        history.load_range("SBER", QDate(2020, 1, 1), QDate::currentDate(), 24);
        QTimer::singleShot(60000, &app, [&] { app.exit(1); });
        return app.exec();
    }
    std::unique_ptr<QTemporaryDir> private_settings;
    if (privacy) {
        qputenv("ALOR_REFRESH_TOKEN", "ENVIRONMENT_CANARY_MUST_NOT_BE_IMPORTED");
        private_settings = std::make_unique<QTemporaryDir>();
        if (!private_settings->isValid())
            return 1;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, private_settings->path());
    }
    if (args.contains("--check-history")) {
        live::MarketHistory history;
        QObject::connect(&history, &live::MarketHistory::loaded, &app,
                         [&](const QString &, int, const QVector<live::Candle> &bars, bool) {
                             std::printf("Public candles online check: %lld bars\n",
                                         static_cast<long long>(bars.size()));
                             app.exit(bars.isEmpty() ? 1 : 0);
                         });
        QObject::connect(&history, &live::MarketHistory::failed, &app, [&](const QString &) {
            std::printf("Public candles online check: FAIL\n");
            app.exit(1);
        });
        history.load("SBER", 0);
        QTimer::singleShot(20000, &app, [&] { app.exit(1); });
        return app.exec();
    }
    live::MainWindow window(smoke || moex || tools || stress || profile || visuals || soak || lab ||
                            online_lab);
    window.show();
    if (online_lab) {
        window.start_lab_online_test();
        auto *check = new QTimer(&app);
        QObject::connect(check, &QTimer::timeout, &app, [&] {
            if (window.lab_online_ready()) {
                std::printf("Public laboratory integration: PASS\n");
                app.exit(0);
            }
        });
        check->start(250);
        QTimer::singleShot(40000, &app, [&] {
            std::printf("Public laboratory integration: FAIL\n");
            app.exit(1);
        });
    }
    if (smoke || moex || tools || stress || profile || visuals || privacy || soak || lab) {
        if (soak)
            window.start_soak_test();
        else if (moex)
            window.start_moex_test();
        else if (!privacy)
            window.start_demo_test(stress || profile ? 20 : 4);
        if (stress)
            QTimer::singleShot(100, &app, [&] {
                const bool ok = window.stress_test();
                std::printf("Bounded history stress (500000 observations): %s\n", ok ? "PASS" : "FAIL");
                app.exit(ok ? 0 : 1);
            });
        else if (profile || soak) {
            auto *sample_timer = new QTimer(&app);
            QObject::connect(sample_timer, &QTimer::timeout, &app, [&] {
                std::printf("%s\n", window.performance_status().toUtf8().constData());
                std::fflush(stdout);
            });
            sample_timer->start(soak ? (soak_ms > 600000 ? 60000 : 5000) : 1000);
            QTimer::singleShot(soak ? soak_ms : 15000, &app, [&] {
                const bool ok = !soak || window.soak_ready();
                std::printf("%s finished; chart rebuilds: %llu; %s\n", soak ? "Soak" : "Profile",
                            static_cast<unsigned long long>(window.chart_rebuilds()), ok ? "PASS" : "FAIL");
                app.exit(ok ? 0 : 1);
            });
        } else
            QTimer::singleShot(smoke || tools || visuals || privacy || lab ? 1800 : 14000, &app, [&] {
                const bool ok = moex      ? window.has_any_data()
                                : tools   ? window.exercise_tools_test()
                                : visuals ? window.exercise_visuals_test()
                                : privacy ? window.exercise_privacy_test()
                                : lab     ? window.exercise_lab_test()
                                          : window.has_demo_data();
                QTimer::singleShot(tools ? 650 : 100, &app, [&, ok] {
                    const auto rebuilds = window.chart_rebuilds();
                    if (lab) {
                        const int view = args.indexOf("--lab-view");
                        if (view >= 0 && view + 1 < args.size())
                            window.select_lab_test_view(args[view + 1].toInt());
                    }
                    if (visuals) {
                        const int view = args.indexOf("--view");
                        if (view >= 0 && view + 1 < args.size())
                            window.select_visual_test(args[view + 1].toInt());
                    }
                    QTimer::singleShot(tools ? 650 : 0, &app, [&, ok, rebuilds] {
                        const bool passed = ok && (!tools || window.chart_rebuilds() == rebuilds);
                        const int index = args.indexOf("--screenshot");
                        if (index >= 0 && index + 1 < args.size())
                            window.grab().save(args[index + 1]);
                        std::printf("%s: %s\n",
                                    moex      ? "MOEX online check"
                                    : tools   ? "GUI tools test"
                                    : visuals ? "GUI visuals test"
                                    : privacy ? "GUI privacy/lifecycle test"
                                    : lab     ? "GUI laboratory test"
                                              : "GUI smoke test",
                                    passed ? "PASS" : "FAIL");
                        app.exit(passed ? 0 : 1);
                    });
                });
            });
    }
    return app.exec();
}
