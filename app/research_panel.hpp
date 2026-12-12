#pragma once
#include "instrument_catalog.hpp"
#include "history_disk_cache.hpp"
#include "market_history.hpp"
#include "portfolio_input.hpp"
#include "quant/attribution.hpp"
#include "quant/bootstrap.hpp"
#include "quant/research.hpp"
#include "quant/robustness.hpp"
#include "research_snapshot.hpp"
#include "visual_chart.hpp"
#include <QSet>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDoubleSpinBox>
#include <QFutureWatcher>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <atomic>
#include <map>
#include <memory>
namespace live {
/** Localized model codes shared by the GUI and explicitly exported reports. */
QString final_validation_html(const quant::HoldoutResult &result);
QString bootstrap_description(const quant::BootstrapResult &result);
QString execution_gate(const std::string &gate);
QString execution_reason(const std::string &code);
struct LabResult {
    std::shared_ptr<const ReplaySnapshot> snapshot;
    quant::Strategy explained_strategy;
    quant::SimConfig explained_config;
    quant::Distribution distribution;
    quant::Stationarity stationarity;
    quant::Correlation correlation;
    std::vector<double> acf, pacf;
    std::vector<quant::Features> features;
    quant::SimResult simulation, baseline;
    quant::WalkForward walk;
    quant::Robustness robustness;
    quant::BootstrapResult bootstrap;
    quant::PerformanceAttribution attribution;
    quant::HoldoutResult holdout;
    bool has_holdout = false;
    QJsonObject parameters;
    QString source, hash;
    QString error;
};
/** Standalone bounded research workspace. All broker interactions remain read-only. */
class ResearchPanel : public QWidget {
    Q_OBJECT
  public:
    explicit ResearchPanel(
        QWidget *parent = nullptr,
        const QUrl &history_base =
            QUrl("https://iss.moex.com/iss/engines/stock/markets/shares/boards/TQBR/securities/"));
    ~ResearchPanel() override;
    void set_symbol(const QString &symbol);
    void set_feed_quality(const QString &text);
    void clear_private_state();
    /** True while an explicitly requested disk cleanup is queued or running. */
    bool disk_cleanup_pending() const { return disk_clear_pending_ || (disk_busy_ && disk_task_operation_ == 4); }
    bool self_test();
    /** Offline regression through the actual final-validation button and worker. */
    bool holdout_self_test();
    /** Generate the explicitly synthetic, frozen defense example and its replay artifacts. */
    bool create_defense_example(const QString &directory);
    /** Open a synthetic packaged project and request its final validation asynchronously. */
    bool start_defense_demo(const QString &project);
    bool defense_package_test(const QString &directory, const QString &pdf_path);
    PortfolioInput portfolio_input() const;
    bool privacy_test();
    void start_online_test();
    bool online_ready();
    void set_test_view(int index);
    /** Navigate without loading data or recalculating; optionally reveal expert analytics. */
    void navigate_to(int index, bool advanced = false);
    void show_demo();
    /** Separate synthetic workspace, without resetting a loaded or running project. */
    void open_studio_demo();
    void open_studio();
    QSize sizeHint() const override { return {1000, 600}; }
    QSize minimumSizeHint() const override { return {640, 350}; }
    int heightForWidth(int) const override { return minimumSizeHint().height(); }

  signals:
    void disk_cleanup_finished(bool success);

  private:
    static std::map<QString, std::vector<quant::Bar>> demo_data(bool hourly);
    void update_journey();
    void explain_bar(int index);
    QSpinBox *explanation_bar_ = nullptr;
    QSpinBox *entry_confirmation_, *exit_confirmation_, *cooldown_bars_, *max_holding_bars_, *signal_delay_;
    QDoubleSpinBox *partial_target_, *partial_fraction_;
    QComboBox *higher_factor_;
    QSpinBox *higher_fast_, *higher_slow_;
    QCheckBox *higher_exit_;
    QLabel *explanation_ = nullptr;
    void next_step();
    bool journey_test();
    QWidget *data_page_, *project_page_, *about_page_, *expert_controls_, *analytics_expert_;
    QVBoxLayout *data_layout_, *quality_layout_;
    QListWidget *journey_;
    QLabel *dataset_context_, *step_title_, *step_hint_, *result_context_, *result_banner_;
    QLabel *return_card_, *drawdown_card_, *fills_card_, *cost_card_;
    QPushButton *next_ = nullptr, *back_ = nullptr, *cancel_button_ = nullptr;
    bool result_current_ = false, show_result_when_ready_ = false, source_dirty_ = false;
    QWidget *workbench_page();
    void setup_workbench();
    void preflight();
    void update_metadata();
    QJsonObject configuration() const;
    bool apply_configuration(const QJsonObject &object, bool validate_only = false);
    quant::SimConfig configuration_settings(const QJsonObject &object) const;
    bool save_project(const QString &path, bool include_account = false);
    bool open_project(const QString &path);
    QString fingerprint(const std::vector<quant::Bar> &bars) const;
    QString report_html(bool compact = false) const;
    void export_report(bool pdf, const QString &destination = {});
    static bool write_report(const QString &html, const QString &path, bool pdf);
    void record_run(const LabResult &result);
    void refresh_runs();
    void setup_experiments(QVBoxLayout *layout);
    bool save_experiments(const QString &path) const;
    bool open_experiments(const QString &path);
    bool experiments_test();
    void compare_experiments();
    void snapshot_operation(bool save, const QString &source_path = {});
    QFutureWatcher<QString> *snapshot_worker_ = nullptr;
    std::shared_ptr<std::atomic<bool>> snapshot_cancel_;
    QLabel *experiment_detail_ = nullptr;
    void refresh_paper();
    void start_live_paper();
    void fetch_reference();
    bool workbench_test();
    bool higher_test();
    bool bootstrap_test();
    bool attribution_test();
    QWidget *attribution_panel();
    void clear_attribution();
    void present_attribution(const LabResult &result);
    QString attribution_html(bool compact) const;
    QLabel *attribution_status_;
    QTableWidget *attribution_months_, *attribution_sections_, *attribution_positions_;
    VisualChart *attribution_chart_;
    QDateEdit *from_, *till_;
    QCheckBox *custom_dates_, *reserve_, *expert_, *save_account_, *save_cash_, *manual_metadata_;
    QCheckBox *backup_ = nullptr;
    QSpinBox *gap_;
    QCheckBox *bootstrap_enabled_;
    QSpinBox *bootstrap_simulations_, *bootstrap_block_, *bootstrap_seed_;
    QLabel *bootstrap_status_;
    VisualChart *bootstrap_chart_, *bootstrap_histogram_;
    QDoubleSpinBox *tick_;
    QPushButton *holdout_open_ = nullptr;
    QTableWidget *holdout_table_ = nullptr;
    void present_holdout_table();
    QLabel *preflight_, *holdout_status_, *metadata_, *reference_status_, *release_status_;
    QTableWidget *stability_, *stress_, *runs_table_, *events_;
    VisualChart *runs_chart_;
    InstrumentCatalog catalog_;
    MarketHistory live_loader_,
        reference_loader_{nullptr, QUrl("https://iss.moex.com/iss/engines/stock/markets/index/securities/")};
    QNetworkAccessManager study_network_;
    QPointer<QNetworkReply> dividend_reply_, release_reply_;
    QTimer live_timer_;
    QString live_symbol_;
    QJsonObject paper_parameters_;
    bool local_project_ = false, exporting_ = false;
    int live_interval_ = 24;
    qint64 live_last_ = 0;
    bool live_paper_ = false, evaluate_holdout_ = false;
    quint64 study_generation_ = 0;
    int paper_manual_stop_ = -1;
    int attempts_ = 0;
    QString holdout_key_;
    struct SavedRun {
        QString label, hash, source;
        QJsonObject parameters;
        quant::Metrics metrics;
        std::vector<double> equity;
        double oos = quant::unavailable();
        QString hypothesis;
        bool imported = false;
        std::shared_ptr<const ReplaySnapshot> snapshot;
    };
    std::vector<SavedRun> runs_;
    std::map<QString, bool> holdout_used_;
    struct RuleUi {
        QCheckBox *enabled;
        QComboBox *lhs, *op, *rhs;
        QDoubleSpinBox *value;
        QComboBox *join = nullptr, *open = nullptr, *close = nullptr;
    };
    QWidget *analytics_page();
    QWidget *strategy_page();
    QWidget *report_page();
    QWidget *paper_page();
    QWidget *rules_box(const QString &title, std::vector<RuleUi> &controls, QCheckBox *&all,
                       QComboBox *&expression_mode, bool entry);
    quant::RuleGroup ui_rules(const std::vector<RuleUi> &controls, bool all, bool custom) const;
    quant::SimConfig settings() const;
    void load_next();
    void schedule_history_next(int delay_ms);
    void finish_history_load(bool interrupted);
    void update_history_queue();
    void setup_calendar();
    void start_calendar();
    void calendar_page(int offset, int page, quint64 generation);
    void finish_calendar(const QString &error = {});
    void cancel_calendar();
    QPointer<QNetworkReply> calendar_reply_;
    QUrl calendar_url_{"https://iss.moex.com/iss/calendars/stock.json"};
    QDate calendar_from_, calendar_till_;
    QMap<QDate, int> calendar_days_;
    QSet<QDate> candle_days_;
    QLabel *calendar_status_ = nullptr;
    QPushButton *calendar_check_ = nullptr;
    qint64 calendar_retry_until_ = 0;
    quint64 calendar_generation_ = 0;
    bool calendar_loading_ = false;
    bool history_queue_active_ = false, history_queue_retried_ = false;
    QDate history_queue_from_, history_queue_till_;
    int history_queue_preset_ = 1;
    QStringList history_queue_results_;
    QLabel *history_queue_status_ = nullptr;
    void begin_history_load(bool force = false);
    void setup_history_manager();
    void refresh_history_manager();
    struct HistoryChoice {
        HistorySetInfo info;
        QString file;
        QString id() const;
        bool is_ram() const { return !info.archived && file.isEmpty(); }
    };
    std::optional<HistoryChoice> selected_history() const;
    QVector<HistoryChoice> history_choices_;
    HistoryDiskCatalog disk_catalog_;
    void prepare_history_set(const QString &symbol, QDate from, QDate till, int interval);
    bool history_manager_test();
    void setup_disk_cache(QVBoxLayout *layout);
    void refresh_disk_controls();
    void disk_operation(int operation); // 0 list, 1 save, 2 open, 3 trim, 4 clear
    void reset_disk_cache();
    bool disk_cache_test();
    struct DiskReply {
        HistoryDiskCatalog catalog;
        std::optional<HistoryDataset> opened;
        QString message;
        bool success = false;
    };
    QFutureWatcher<DiskReply> *disk_worker_ = nullptr;
    std::shared_ptr<std::atomic<bool>> disk_cancel_;
    QCheckBox *disk_enabled_ = nullptr;
    QSpinBox *disk_quota_ = nullptr;
    QLabel *disk_status_ = nullptr;
    QPushButton *disk_save_ = nullptr, *disk_refresh_ = nullptr;
    QPushButton *disk_trim_ = nullptr, *disk_clear_ = nullptr;
    QString disk_directory_;
    bool disk_busy_ = false, disk_clear_pending_ = false;
    quint64 disk_study_generation_ = 0;
    int disk_task_operation_ = 0;

    QPushButton *history_archive_remove_ = nullptr;
    QPushButton *history_archive_clear_ = nullptr;
    QComboBox *history_sets_ = nullptr;
    QLabel *history_details_ = nullptr, *history_checkpoint_ = nullptr;
    QPushButton *history_restore_ = nullptr, *history_resume_ = nullptr, *history_refresh_ = nullptr;
    QPushButton *history_extend_ = nullptr, *history_prepend_ = nullptr, *history_recheck_ = nullptr;
    QDateEdit *history_extend_till_ = nullptr, *history_prepend_from_ = nullptr;
    QDateEdit *history_recheck_from_ = nullptr, *history_recheck_till_ = nullptr;
    bool force_history_ = false, reuse_history_ = false;
    QMap<QString, QString> history_origins_;
    bool calculate();
    void present(const LabResult &result);
    void show_distribution();
    void demo(bool hourly = false);
    void start_paper();
    void step_paper();
    void update_paper();
    void stop_paper(const QString &reason);
    void cancel_work();
    std::vector<quant::Bar> selected_bars() const;
    QLineEdit *symbols_;
    QComboBox *period_, *selected_, *distribution_mode_, *ambiguity_;
    QSpinBox *window_, *lags_, *adf_lags_, *kpss_lags_, *fast_, *slow_, *lot_, *annual_, *train_, *test_,
        *max_entries_;
    QDoubleSpinBox *cash_, *commission_, *fixed_, *spread_, *slippage_, *allocation_, *stop_, *target_,
        *risk_, *max_dd_, *daily_, *participation_;
    QCheckBox *entry_all_, *exit_all_;
    QComboBox *entry_expression_, *exit_expression_;
    std::vector<RuleUi> entry_rules_, exit_rules_;
    QPushButton *calculate_, *load_;
    QPushButton *paper_play_ = nullptr, *paper_step_ = nullptr;
    QLabel *status_, *quality_, *live_quality_, *statistics_, *tests_, *feature_text_, *report_,
        *paper_status_;
    QTableWidget *correlations_, *folds_, *journal_, *features_table_, *backtest_journal_;
    QTabWidget *tabs_;
    VisualChart *distribution_chart_, *acf_chart_, *price_chart_, *equity_chart_, *drawdown_chart_,
        *paper_chart_;
    MarketHistory loader_;
    QFutureWatcher<LabResult> *worker_ = nullptr;
    std::shared_ptr<std::atomic<bool>> cancel_;
    QTimer paper_timer_;
    std::map<QString, std::vector<quant::Bar>> data_;
    QStringList requested_;
    QStringList diagnostics_;
    int request_index_ = 0;
    bool loading_ = false, synthetic_ = false;
    std::unique_ptr<quant::PaperEngine> paper_;
    std::vector<quant::Bar> paper_bars_;
    std::size_t paper_index_ = 0;
    LabResult last_result_;
    QString paper_source_;
};
} // namespace live
