#include "research_snapshot.hpp"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <doctest/doctest.h>
namespace {
live::ReplaySnapshot example(int count = 180) {
    live::ReplaySnapshot s;
    s.config.strategy.fast = 2;
    s.config.strategy.slow = 4;
    s.config.tick_size = .01;
    s.config.lot = 10;
    for (int i = 0; i < count; ++i) {
        const auto t = 1700000000000LL + i * 86400000LL;
        const double p = 100 + (i % 12 < 6 ? i % 6 : 6 - i % 6);
        s.bars.push_back({t, t + 86400000, p, p + 1, p - 1, p, 10000, 10800});
    }
    s.reference = quant::backtest(s.bars, s.config);
    return s;
}
QByteArray encode(const QJsonObject &object) { return QJsonDocument(object).toJson(QJsonDocument::Compact); }
QJsonObject legacy_without_higher(QJsonObject root) {
    auto c = root["config"].toObject();
    for (const auto *key : {"higher_factor", "higher_fast", "higher_slow", "higher_exit"})
        c.remove(key);
    root["config"] = c;
    auto r = root["reference"].toObject();
    r.remove("higher");
    if (r.contains("trace")) {
        auto trace = r["trace"].toArray();
        for (int i = 0; i < trace.size(); ++i) {
            auto row = trace[i].toArray();
            while (row.size() > 21)
                row.removeLast();
            trace[i] = row;
        }
        r["trace"] = trace;
    }
    root["reference"] = r;
    return root;
}
QJsonObject legacy_without_partial(QJsonObject root) {
    root = legacy_without_higher(root);
    auto c = root["config"].toObject();
    c.remove("partial_target");
    c.remove("partial_fraction");
    root["config"] = c;
    auto r = root["reference"].toObject();
    r.remove("partial_remaining");
    r.remove("partial_fills");
    if (r.contains("trace")) {
        auto trace = r["trace"].toArray();
        for (int i = 0; i < trace.size(); ++i) {
            auto row = trace[i].toArray();
            while (row.size() > 18)
                row.removeLast();
            trace[i] = row;
        }
        r["trace"] = trace;
    }
    root["reference"] = r;
    return root;
}
} // namespace
TEST_CASE("Snapshot reproduces complete causal backtest independently of UI settings") {
    const auto s = example();
    std::atomic<bool> cancelled{false};
    const auto bytes = live::encode_snapshot(s, "СИНТЕТИЧЕСКОЕ ДЕМО", "Опыт", "Комиссии включены");
    CHECK(live::verify_snapshot(bytes, cancelled).startsWith(QStringLiteral("СОВПАЛО:")));
    auto root = QJsonDocument::fromJson(bytes).object();
    SUBCASE("tampered OHLCV hash is rejected") {
        auto bars = root["bars"].toArray();
        auto b = bars[0].toArray();
        b[5] = 100.1;
        bars[0] = b;
        root["bars"] = bars;
        CHECK_THROWS(live::verify_snapshot(encode(root), cancelled));
    }
    SUBCASE("changed reference is reported without claiming success") {
        auto r = root["reference"].toObject();
        auto e = r["equity"].toArray();
        e[0] = e[0].toDouble() + 100;
        r["equity"] = e;
        root["reference"] = r;
        CHECK(live::verify_snapshot(encode(root), cancelled).startsWith(QStringLiteral("НЕ СОВПАЛО:")));
    }
    SUBCASE("missing parameters cannot inherit current defaults") {
        auto c = root["config"].toObject();
        c.remove("lot");
        root["config"] = c;
        CHECK_THROWS(live::verify_snapshot(encode(root), cancelled));
    }
    SUBCASE("huge indicator allocation is rejected before creating an engine") {
        auto c = root["config"].toObject();
        c["slow"] = 1000000000;
        root["config"] = c;
        CHECK_THROWS(live::verify_snapshot(encode(root), cancelled));
    }
    SUBCASE("unknown engine is rejected") {
        root["engine"] = "future-model";
        CHECK_THROWS(live::verify_snapshot(encode(root), cancelled));
    }
    SUBCASE("fractional timestamp and invalid schema are rejected") {
        auto bars = root["bars"].toArray();
        auto b = bars[0].toArray();
        b[0] = b[0].toDouble() + .5;
        bars[0] = b;
        root["bars"] = bars;
        CHECK_THROWS(live::verify_snapshot(encode(root), cancelled));
    }
    SUBCASE("cancelled work cannot report success") {
        cancelled = true;
        CHECK(live::verify_snapshot(bytes, cancelled).contains(QStringLiteral("отменена")));
    }
}
TEST_CASE("Snapshot limits remain bounded at 5000 candles") {
    std::atomic<bool> cancelled{false};
    const auto s = example(5000);
    const auto bytes = live::encode_snapshot(s, "DEMO", "Boundary", {});
    CHECK(bytes.size() < live::snapshot_byte_limit);
    CHECK(live::verify_snapshot(bytes, cancelled).startsWith(QStringLiteral("СОВПАЛО:")));
    CHECK_THROWS(live::verify_snapshot(QByteArray(live::snapshot_byte_limit + 1, ' '), cancelled));
}
TEST_CASE("Snapshots preserve temporal settings and verify actual execution trace") {
    auto s = example();
    s.config.entry_confirmation = 2;
    s.config.exit_confirmation = 3;
    s.config.cooldown_bars = 4;
    s.config.max_holding_bars = 5;
    s.config.strategy.entry.rules.resize(4);
    s.config.strategy.exit.rules.resize(4);
    for (int i = 1; i < 4; ++i) {
        s.config.strategy.entry.rules[i].enabled = false;
        s.config.strategy.exit.rules[i].enabled = false;
    }
    s.reference = quant::backtest(s.bars, s.config, 0, true);
    std::atomic<bool> cancelled{false};
    const auto bytes = live::encode_snapshot(s, "DEMO", "Timing", {});
    CHECK(live::verify_snapshot(bytes, cancelled).startsWith(QStringLiteral("СОВПАЛО:")));
    auto root = QJsonDocument::fromJson(bytes).object();
    SUBCASE("trace tampering is reported") {
        auto ref = root["reference"].toObject();
        auto trace = ref["trace"].toArray();
        auto row = trace[0].toArray();
        row[3] = row[3].toDouble() + 1;
        trace[0] = row;
        ref["trace"] = trace;
        root["reference"] = ref;
        CHECK(live::verify_snapshot(encode(root), cancelled).startsWith(QStringLiteral("НЕ СОВПАЛО:")));
    }
    SUBCASE("new schema cannot silently default a missing timing setting") {
        auto c = root["config"].toObject();
        c.remove("cooldown_bars");
        root["config"] = c;
        CHECK_THROWS(live::verify_snapshot(encode(root), cancelled));
    }
}
TEST_CASE("Version one default snapshots replay with explicit legacy timing defaults") {
    auto s = example();
    auto root = QJsonDocument::fromJson(live::encode_snapshot(s, "DEMO", "Legacy", {})).object();
    root["schema"] = 1;
    root["engine"] = "qpl-single-backtest-v1";
    root = legacy_without_partial(root);
    auto config = root["config"].toObject();
    for (const auto *key : {"entry", "exit"}) {
        auto group = config[key].toObject();
        group.remove("expression");
        config[key] = group;
    }
    for (const auto *key : {"entry_confirmation", "exit_confirmation", "cooldown_bars", "max_holding_bars"})
        config.remove(key);
    root["config"] = config;
    std::atomic<bool> cancelled{false};
    CHECK(live::verify_snapshot(encode(root), cancelled).startsWith(QStringLiteral("СОВПАЛО:")));
}
TEST_CASE("Maximum-length traced snapshot stays within its byte budget") {
    auto s = example(5000);
    s.reference = quant::backtest(s.bars, s.config, 0, true);
    REQUIRE(s.reference.trace.size() == 5000);
    const auto bytes = live::encode_snapshot(s, "DEMO", "Trace boundary", {});
    CHECK(bytes.size() < live::snapshot_byte_limit);
    std::atomic<bool> cancelled{false};
    CHECK(live::verify_snapshot(bytes, cancelled).startsWith(QStringLiteral("СОВПАЛО:")));
}
TEST_CASE("Nested snapshot reproduces expression and rejects unknown tokens or references") {
    auto s = example();
    s.config.strategy.entry.rules.resize(4);
    for (auto &r : s.config.strategy.entry.rules)
        r = {quant::Feature::Close, quant::Feature::Constant, quant::Compare::Above, 100, true};
    s.config.strategy.entry.expression = {0, 1, 2, -2, -1, 3, -1};
    s.reference = quant::backtest(s.bars, s.config, 0, true);
    auto root = QJsonDocument::fromJson(live::encode_snapshot(s, "DEMO", "Nested", {})).object();
    std::atomic<bool> cancelled{false};
    CHECK(live::verify_snapshot(encode(root), cancelled).startsWith(QStringLiteral("СОВПАЛО:")));
    {
        auto bad = root;
        auto c = bad["config"].toObject();
        auto g = c["entry"].toObject();
        g.remove("expression");
        c["entry"] = g;
        bad["config"] = c;
        CHECK_THROWS(live::verify_snapshot(encode(bad), cancelled));
    }
    for (const auto &tokens : std::vector<QJsonArray>{{0, 1, 2, -2, -1, 999, -1},
                                                      {0, 1, 2, -3, -1, 3, -1},
                                                      {0, 0, -1},
                                                      {4294967296.0, 1, 2, -2, -1, 3, -1}}) {
        auto bad = root;
        auto c = bad["config"].toObject();
        auto g = c["entry"].toObject();
        g["expression"] = tokens;
        c["entry"] = g;
        bad["config"] = c;
        CHECK_THROWS(live::verify_snapshot(encode(bad), cancelled));
    }
}
TEST_CASE("Version two flat snapshots retain timing and traces without inventing a formula") {
    auto s = example();
    s.config.cooldown_bars = 2;
    s.config.max_holding_bars = 3;
    s.reference = quant::backtest(s.bars, s.config, 0, true);
    auto root = QJsonDocument::fromJson(live::encode_snapshot(s, "DEMO", "V2", {})).object();
    root["schema"] = 2;
    root["engine"] = "qpl-single-backtest-v2";
    root = legacy_without_partial(root);
    auto c = root["config"].toObject();
    for (const auto *key : {"entry", "exit"}) {
        auto g = c[key].toObject();
        g.remove("expression");
        c[key] = g;
    }
    root["config"] = c;
    std::atomic<bool> cancelled{false};
    CHECK(live::verify_snapshot(encode(root), cancelled).startsWith(QStringLiteral("СОВПАЛО:")));
}
TEST_CASE("Version three snapshots preserve nested formulas without enabling a partial stage") {
    auto s = example();
    s.config.strategy.entry.rules.resize(4);
    s.config.strategy.entry.expression = {0, 1, 2, -2, -1, 3, -1};
    s.reference = quant::backtest(s.bars, s.config, 0, true);
    auto root =
        legacy_without_partial(QJsonDocument::fromJson(live::encode_snapshot(s, "DEMO", "V3", {})).object());
    root["schema"] = 3;
    root["engine"] = "qpl-single-backtest-v3";
    std::atomic<bool> cancelled{false};
    CHECK(live::verify_snapshot(encode(root), cancelled).startsWith(QStringLiteral("СОВПАЛО:")));
}
TEST_CASE("Partial-stage snapshot freezes quantity, fees and pending state") {
    auto s = example();
    s.config.strategy.buy_hold = true;
    s.config.stop_fraction = s.config.target_fraction = 0;
    s.config.partial_target_fraction = .01;
    s.config.partial_exit_fraction = .5;
    s.reference = quant::backtest(s.bars, s.config, 0, true);
    REQUIRE(s.reference.metrics.partial_fills > 0);
    const auto root = QJsonDocument::fromJson(live::encode_snapshot(s, "DEMO", "Partial", {})).object();
    std::atomic<bool> cancelled{false};
    CHECK(live::verify_snapshot(encode(root), cancelled).startsWith(QStringLiteral("СОВПАЛО:")));
    SUBCASE("partial counter cannot be fractional") {
        auto bad = root;
        auto r = bad["reference"].toObject();
        r["partial_fills"] = s.reference.metrics.partial_fills + 1e-9;
        bad["reference"] = r;
        CHECK(live::verify_snapshot(encode(bad), cancelled).startsWith(QStringLiteral("НЕ СОВПАЛО:")));
    }
    SUBCASE("schema four requires the new stage settings") {
        auto bad = root;
        auto c = bad["config"].toObject();
        c.remove("partial_fraction");
        bad["config"] = c;
        CHECK_THROWS(live::verify_snapshot(encode(bad), cancelled));
    }
}

TEST_CASE("Schema four replays with explicit disabled higher filter") {
    auto s = example();
    s.reference = quant::backtest(s.bars, s.config, 0, true);
    auto root =
        legacy_without_higher(QJsonDocument::fromJson(live::encode_snapshot(s, "DEMO", "v4", {})).object());
    root["schema"] = 4;
    root["engine"] = "qpl-single-backtest-v4";
    std::atomic<bool> cancelled{false};
    CHECK(live::verify_snapshot(encode(root), cancelled).startsWith(QStringLiteral("СОВПАЛО:")));
}
TEST_CASE("Higher closed-hour snapshot reproduces and detects changed "
          "confirmation state") {
    auto s = example(5000);
    for (std::size_t i = 0; i < s.bars.size(); ++i) {
        s.bars[i].time = 20000LL * 86400000 - 10800000 + static_cast<long long>(i) * 3600000;
        s.bars[i].end = s.bars[i].time + 3600000;
    }
    s.config.higher_factor = 4;
    s.config.higher_fast = 2;
    s.config.higher_slow = 5;
    s.config.higher_confirm_exit = true;
    s.reference = quant::backtest(s.bars, s.config, 0, true);
    REQUIRE(s.reference.higher.ready);
    const auto bytes = live::encode_snapshot(s, "DEMO H1", "Higher", {});
    CHECK(bytes.size() < live::snapshot_byte_limit);
    std::atomic<bool> cancelled{false};
    CHECK(live::verify_snapshot(bytes, cancelled).startsWith(QStringLiteral("СОВПАЛО:")));
    auto root = QJsonDocument::fromJson(bytes).object();
    SUBCASE("tampered higher reference cannot report success") {
        auto r = root["reference"].toObject();
        auto higher = r["higher"].toArray();
        higher[0] = false;
        r["higher"] = higher;
        root["reference"] = r;
        CHECK(live::verify_snapshot(encode(root), cancelled).startsWith(QStringLiteral("НЕ СОВПАЛО:")));
    }
    SUBCASE("missing higher setting cannot inherit defaults") {
        auto c = root["config"].toObject();
        c.remove("higher_fast");
        root["config"] = c;
        CHECK_THROWS(live::verify_snapshot(encode(root), cancelled));
    }
}
TEST_CASE("Research snapshot repeats frozen trading checks including bootstrap and holdout") {
    auto s = example(180);
    live::ResearchChecks settings;
    settings.train = 60; settings.test = 20; settings.manual_attempts = 7;
    settings.bootstrap_enabled = true;
    settings.bootstrap_config = {100, 5, 123};
    settings.holdout_split = 144; settings.holdout_gap = 2;
    std::atomic<bool> cancel{false};
    s.research = std::make_shared<const live::ResearchChecks>(
        live::run_research_checks(s.bars, s.config, s.reference, settings, cancel));
    auto root = QJsonDocument::fromJson(live::encode_snapshot(s, "DEMO", "Full", "hypothesis")).object();
    REQUIRE(root["schema"] == 8);
    CHECK(live::verify_snapshot(encode(root), cancel).contains(QStringLiteral("стратегия и база на одном периоде повторены")));
    SUBCASE("changed walk, stress, baseline, bootstrap or holdout reference never reports success") {
        for (const auto *key : {"walk", "stress", "stability", "baseline", "bootstrap", "holdout"}) {
            auto bad = root;
            auto research = bad["research"].toObject();
            auto ref = research["reference"].toObject();
            ref[key] = QJsonObject{};
            research["reference"] = ref; bad["research"] = research;
            CHECK(live::verify_snapshot(encode(bad), cancel).startsWith(QStringLiteral("НЕ СОВПАЛО:")));
        }
    }
    SUBCASE("unsafe settings, missing options and unknown fields are rejected") {
        for (const auto &edit : std::vector<std::pair<QString, QJsonValue>>{
                 {"train", 59}, {"test", 101}, {"seed", "4294967296"}, {"seed", "00123"},
                 {"holdout_split", 179}, {"holdout_gap", -1}, {"simulations", 1000000},
                 {"block", 0}, {"manual_attempts", 0}, {"unknown", true}}) {
            auto bad = root; auto research = bad["research"].toObject();
            auto options = research["settings"].toObject(); options[edit.first] = edit.second;
            research["settings"] = options; bad["research"] = research;
            CHECK_THROWS(live::verify_snapshot(encode(bad), cancel));
        }
        auto research = root["research"].toObject();
        auto options = research["settings"].toObject(); options.remove("bootstrap_enabled");
        research["settings"] = options; root["research"] = research;
        CHECK_THROWS(live::verify_snapshot(encode(root), cancel));
    }
    SUBCASE("cancelled replay does not publish a comparison") {
        cancel.store(true);
        CHECK(live::verify_snapshot(encode(root), cancel).contains(QStringLiteral("отменена")));
        CHECK_THROWS(live::run_research_checks(s.bars, s.config, s.reference, settings, cancel));
        CHECK_THROWS(quant::walk_forward(s.bars, s.config, 60, 20, &cancel));
        CHECK_THROWS(quant::final_holdout(s.bars, s.config, 144, 2, &cancel));
    }
}
TEST_CASE("Research snapshot with closed reserve contains only research bars and no invented holdout") {
    auto s = example(144);
    live::ResearchChecks settings;
    std::atomic<bool> cancel{false};
    s.research = std::make_shared<const live::ResearchChecks>(
        live::run_research_checks(s.bars, s.config, s.reference, settings, cancel));
    auto bytes = live::encode_snapshot(s, "DEMO", "Reserved", "");
    const auto root = QJsonDocument::fromJson(bytes).object();
    CHECK(root["bars"].toArray().size() == 144);
    CHECK_FALSE(root["research"].toObject()["reference"].toObject().contains("holdout"));
    CHECK_FALSE(root["research"].toObject()["reference"].toObject().contains("bootstrap"));
    CHECK(live::verify_snapshot(bytes, cancel).contains(QStringLiteral("holdout: не открывался")));
}
TEST_CASE("Maximum research snapshot is bounded and freezes bootstrap seed") {
    auto s = example(5000);
    s.reference = quant::backtest(s.bars, s.config, 0, true);
    live::ResearchChecks settings;
    settings.bootstrap_enabled = true;
    settings.bootstrap_config = {100, 10, 123};
    settings.holdout_split = 4000;
    std::atomic<bool> cancel{false};
    s.research = std::make_shared<const live::ResearchChecks>(
        live::run_research_checks(s.bars, s.config, s.reference, settings, cancel));
    const auto bytes = live::encode_snapshot(s, "DEMO", "Bounded research", "");
    CHECK(bytes.size() <= live::snapshot_byte_limit);
    CHECK(live::verify_snapshot(bytes, cancel).startsWith(QStringLiteral("СОВПАЛО:")));
    auto root = QJsonDocument::fromJson(bytes).object();
    auto research = root["research"].toObject();
    auto options = research["settings"].toObject(); options["seed"] = "321";
    research["settings"] = options; root["research"] = research;
    CHECK(live::verify_snapshot(encode(root), cancel).startsWith(QStringLiteral("НЕ СОВПАЛО:")));
}
TEST_CASE("Schema eight holds to the end and replays older schemas with their saved baseline") {
    auto s = example(180);
    live::ResearchChecks settings; settings.holdout_split = 144; settings.holdout_gap = 2;
    std::atomic<bool> cancel{false};
    s.research = std::make_shared<const live::ResearchChecks>(
        live::run_research_checks(s.bars, s.config, s.reference, settings, cancel));
    auto root = QJsonDocument::fromJson(live::encode_snapshot(s, "DEMO", "Final comparison", "")).object();
    REQUIRE(root["schema"] == 8);
    CHECK(live::verify_snapshot(encode(root), cancel).startsWith(QStringLiteral("СОВПАЛО:")));
    auto research = root["research"].toObject(); auto ref = research["reference"].toObject();
    auto holdout = ref["holdout"].toObject();
    SUBCASE("tampered final baseline cannot pass") {
        auto b = holdout["baseline"].toObject(); auto e = b["equity"].toArray(); e[0] = 9;
        b["equity"] = e; holdout["baseline"] = b; ref["holdout"] = holdout;
        research["reference"] = ref; root["research"] = research;
        CHECK(live::verify_snapshot(encode(root), cancel).startsWith(QStringLiteral("НЕ СОВПАЛО:")));
    }
    SUBCASE("schemas six and seven keep their full-period reference") {
        auto legacy = s;
        legacy.research.reset();
        legacy.reference = quant::buy_hold(s.bars, s.config, 0, quant::BuyHoldModel::LegacyStrategyExit);
        const QJsonValue old_reference = QJsonDocument::fromJson(
            live::encode_snapshot(legacy, "DEMO", "Original baseline", "")).object()["reference"];
        REQUIRE(old_reference != ref["baseline"]);
        root["schema"] = 7;
        research["reference"] = ref; root["research"] = research;
        CHECK(live::verify_snapshot(encode(root), cancel).startsWith(QStringLiteral("НЕ СОВПАЛО:")));
        ref["baseline"] = old_reference;
        research["reference"] = ref; root["research"] = research;
        const auto seven = live::verify_snapshot(encode(root), cancel);
        CHECK(seven.startsWith(QStringLiteral("СОВПАЛО:")));
        CHECK(seven.contains(QStringLiteral("модель снимка схемы 7")));
        root["schema"] = 6; holdout.remove("baseline"); ref["holdout"] = holdout;
        research["reference"] = ref; root["research"] = research;
        const auto result = live::verify_snapshot(encode(root), cancel);
        CHECK(result.startsWith(QStringLiteral("СОВПАЛО:")));
        CHECK(result.contains(QStringLiteral("база финального периода в старой схеме не проверялась")));
    }
}
