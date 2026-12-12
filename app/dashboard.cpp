#include "function_search.hpp"
#include "main_window.hpp"
#include <QDateTime>
#include <QDockWidget>
#include <QHeaderView>
#include <QListWidget>
#include <QMenu>
#include <QSettings>
#include <QStatusBar>
#include <QToolBar>
#include <QVBoxLayout>

namespace live {
void MainWindow::show_dashboard() {
    if (dashboard_) {
        dashboard_->showNormal();
        dashboard_->raise();
        dashboard_->activateWindow();
        return;
    }
    auto *window = new QMainWindow(this, Qt::Window);
    dashboard_ = window;
    window->setObjectName("workspaceDashboard");
    window->setWindowTitle("Мои панели  /  Quant Price Live");
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->setDockNestingEnabled(true);
    window->resize(1070, 640);
    auto *bar = window->addToolBar("Рабочее место");
    bar->setObjectName("toolbar");
    bar->setMovable(false);
    auto *panels = new QMenu(window);
    auto *choose = new QPushButton("Панели");
    choose->setMenu(panels);
    bar->addWidget(choose);
    auto dock = [&](QString id, QString title, QWidget *content, Qt::DockWidgetArea area) {
        auto *panel = new QDockWidget(title, window);
        panel->setObjectName(id);
        panel->setWidget(content);
        window->addDockWidget(area, panel);
        panels->addAction(panel->toggleViewAction());
        return panel;
    };
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    auto *source = new QLabel;
    source->setTextFormat(Qt::PlainText);
    source->setWordWrap(true);
    source->setStyleSheet("color:#f6ce6b;background:#14293c;padding:9px");
    layout->addWidget(source);
    auto *grid = new QTableView;
    grid->setModel(table_->model());
    grid->setSelectionMode(QAbstractItemView::SingleSelection);
    grid->setSelectionBehavior(QAbstractItemView::SelectRows);
    grid->setEditTriggers(QAbstractItemView::NoEditTriggers);
    grid->horizontalHeader()->setSectionsMovable(true);
    grid->verticalHeader()->hide();
    grid->setAlternatingRowColors(true);
    grid->setAccessibleName("Таблица основной сессии");
    layout->addWidget(grid);
    auto *prices = dock("quotes", "Текущая сессия", page, Qt::RightDockWidgetArea);
    prices->setFeatures(QDockWidget::DockWidgetFloatable | QDockWidget::DockWidgetMovable);
    auto open = [this, window](int row) {
        if (row >= 0 && row < table_->rowCount())
            table_->selectRow(row);
        tabs_->setCurrentIndex(0);
        window->lower();
        raise();
        activateWindow();
    };
    connect(grid, &QTableView::doubleClicked, window, [open](const QModelIndex &i) { open(i.row()); });
    grid->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(grid, &QWidget::customContextMenuRequested, window, [grid, open](QPoint p) {
        const auto index = grid->indexAt(p);
        auto *menu = new QMenu(grid);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->addAction("Открыть в котировках", grid, [open, index] { open(index.row()); });
        for (int k = 1; k < grid->model()->columnCount(); ++k) {
            auto *action = menu->addAction(grid->model()->headerData(k, Qt::Horizontal).toString());
            action->setCheckable(true);
            action->setChecked(!grid->isColumnHidden(k));
            connect(action, &QAction::toggled, grid, [grid, k](bool on) { grid->setColumnHidden(k, !on); });
        }
        menu->popup(grid->viewport()->mapToGlobal(p));
    });
    auto *sidebar = new QWidget;
    auto *side = new QVBoxLayout(sidebar);
    auto *shortcuts = new QListWidget;
    shortcuts->setAccessibleName("Перетащите пункты, чтобы изменить порядок");
    shortcuts->setDragDropMode(QAbstractItemView::InternalMove);
    auto *selector = new QComboBox;
    selector->setAccessibleName("Добавить переход");
    selector->setMinimumContentsLength(15);
    selector->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    for (auto &dest : function_destinations())
        selector->addItem(dest.title);
    auto insert = [shortcuts, selector](int i) {
        if (i < 0 || i >= selector->count() || shortcuts->count() >= 24)
            return;
        for (int j = 0; j < shortcuts->count(); ++j)
            if (shortcuts->item(j)->data(Qt::UserRole).toInt() == i)
                return;
        auto *item = new QListWidgetItem(selector->itemText(i), shortcuts);
        item->setData(Qt::UserRole, i);
        item->setToolTip(function_destinations()[i].detail);
    };
    for (int i = 0; i < 6; ++i)
        insert(i);
    auto *add = new QPushButton("Добавить");
    auto *remove = new QPushButton("Убрать выбранный пункт");
    side->addWidget(selector);
    side->addWidget(add);
    side->addWidget(shortcuts);
    side->addWidget(remove);
    connect(add, &QPushButton::clicked, window, [=] { insert(selector->currentIndex()); });
    connect(remove, &QPushButton::clicked, window,
            [=] { delete shortcuts->takeItem(shortcuts->currentRow()); });
    connect(shortcuts, &QListWidget::itemActivated, window, [this, window](QListWidgetItem *item) {
        navigate_function(item->data(Qt::UserRole).toInt());
        window->lower();
        raise();
        activateWindow();
    });
    dock("navigation", "Быстрые переходы", sidebar, Qt::LeftDockWidgetArea);
    auto *events = new QListWidget;
    events->setAccessibleName("Последние 100 уведомлений этого окна");
    dock("events", "Уведомления этой сессии", events, Qt::BottomDockWidgetArea);
    auto *resources = new QLabel;
    resources->setWordWrap(true);
    resources->setTextFormat(Qt::PlainText);
    dock("resources", "Ресурсы и качество", resources, Qt::BottomDockWidgetArea);
    auto *clock = new QTimer(window);
    auto refresh = [=] {
        source->setText(banner_->text() + "  ·  " +
                        (grid->model()->rowCount()
                             ? QString("Двойной щелчок открывает график. Правый меняет столбцы.")
                             : QString("Откройте котировки и запустите поток.")));
        QString info =
            QString("Получено %1   ·   дубли %2   ·   старые %3   ·   отклонено %4   ·   сбои сети %5")
                .arg(quality_rx_)
                .arg(quality_dup_)
                .arg(quality_old_)
                .arg(quality_invalid_)
                .arg(quality_network_);
        resources->setText(resource_text_->text() + "\n" + info);
        const auto message = connection_->text().left(256);
        if (!message.isEmpty() && events->property("lastMessage").toString() != message) {
            events->setProperty("lastMessage", message);
            events->insertItem(0, QTime::currentTime().toString("HH:mm:ss") + "  " + message);
            if (events->count() > 100)
                delete events->takeItem(100);
        }
    };
    connect(clock, &QTimer::timeout, window, refresh);
    clock->start(1000);
    refresh();
    bar->addAction("Котировки", window, [=] { open(-1); });
    auto *compact = bar->addAction("Компактно");
    compact->setCheckable(true);
    connect(compact, &QAction::toggled, window, [=](bool on) {
        grid->verticalHeader()->setDefaultSectionSize(on ? 24 : 36);
        grid->setShowGrid(!on);
    });
    auto *slot = new QComboBox;
    slot->setAccessibleName("Профиль размещения");
    slot->addItems({"Макет 1", "Макет 2", "Макет 3"});
    bar->addWidget(slot);
    auto layout_key = [slot] { return "workspace/panel" + QString::number(slot->currentIndex()) + "/"; };
    bar->addAction("Сохранить", window, [=] {
        if (test_mode_)
            return;
        QSettings s;
        auto prefix = layout_key();
        s.setValue(prefix + "layout", window->saveState(1));
        s.setValue(prefix + "header", grid->horizontalHeader()->saveState());
        s.setValue(prefix + "compact", compact->isChecked());
        QVariantList ids;
        for (int i = 0; i < shortcuts->count(); ++i)
            ids.append(shortcuts->item(i)->data(Qt::UserRole));
        s.setValue(prefix + "navigation", ids);
        s.sync();
        window->statusBar()->showMessage(s.status() == QSettings::NoError
                                             ? "Сохранены только макет и переходы."
                                             : "Не удалось сохранить макет.",
                                         5000);
    });
    bar->addAction("Восстановить", window, [=] {
        if (test_mode_)
            return;
        QSettings s;
        auto prefix = layout_key();
        const auto state = s.value(prefix + "layout").toByteArray(),
                   header = s.value(prefix + "header").toByteArray();
        if (state.isEmpty() || state.size() > 32768 || header.size() > 32768 ||
            !window->restoreState(state, 1)) {
            window->statusBar()->showMessage("Макет отсутствует или повреждён.", 5000);
            return;
        }
        grid->horizontalHeader()->restoreState(header);
        compact->setChecked(s.value(prefix + "compact").toBool());
        shortcuts->clear();
        for (auto &id : s.value(prefix + "navigation").toList().mid(0, 24))
            insert(id.toInt());
        window->statusBar()->showMessage("Макет восстановлен.", 5000);
    });
    window->statusBar()->showMessage("Тяните заголовки панелей для перемещения. Двойной щелчок отделяет "
                                     "панель. Enter открывает выбранный переход.");
    window->show();
}
} // namespace live
