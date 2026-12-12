#pragma once
#include "quant/studies.hpp"
#include <QDate>
#include <QMap>
#include <QStringList>
#include <memory>
namespace live::studio_data {
using namespace quant::study;
struct Request {
    QString source;
    QStringList names;
    Universe assets;
    std::vector<Contract> contracts;
    QStringList fallback;
    int peer = 1;
    quant::SimConfig config;
    QMap<QDate, int> calendar;
    bool bic = true;
    int stages = 2, omit = 1, window = 20;
    double trail = .03;
};
struct Output {
    Forecast f;
    Markets m;
    Trials t;
    QString forecast_error, market_error, trial_error;
    QStringList diagnostics;
    int reused = 0;
    qint64 ms = 0;
};
using Data = std::shared_ptr<const Request>;
using Results = std::shared_ptr<const Output>;
/** Aggregate-only report. The caller must explicitly choose a destination. */
bool write_report(const QString &path, const Request &request, const Output &results);
/** Interpret only available diagnostics. No network calls. */
QStringList interpret(const Request &request, const Output &results);
} // namespace live::studio_data
