#include "market_reference.hpp"
#include <QJsonArray>
#include <QJsonObject>
#include <doctest/doctest.h>
#include <random>
namespace {
using namespace live;
TEST_CASE("ISS reference uses a fixed public origin and rejects malformed ticker paths") {
    for (auto kind : {Reference::Dividends, Reference::Splits, Reference::Government, Reference::Funds}) {
        const auto url = reference_url(kind, "SBER");
        CHECK(url.host() == "iss.moex.com");
        CHECK(url.scheme() == "https");
        CHECK(url.userInfo().isEmpty());
        CHECK_FALSE(url.hasFragment());
    }
    for (auto symbol : {"", "sber", "../bad", "../a?key=secret", "%2e", "A#x", "../../", "A b"})
        CHECK(reference_url(Reference::Dividends, symbol).isEmpty());
}
TEST_CASE("Read only validated rows by field name and enforce reference bounds") {
    const auto dividend = Reference::Dividends;
    QJsonArray columns{"REGISTRYCLOSEDATE", "VALUE", "SECID", "CURRENCYID"};
    QJsonArray fields{"2024-01-01", 25.5, "SBER", "RUB"};
    auto make = [&](const QJsonArray &values, int n = 1) {
        QJsonArray rows;
        for (int i = 0; i < n; ++i)
            rows.append(values);
        return QJsonDocument(QJsonObject{{"dividends", QJsonObject{{"columns", columns}, {"data", rows}}}});
    };
    const auto parsed = parse_reference(dividend, make(fields));
    REQUIRE(parsed.valid);
    REQUIRE(parsed.rows.size() == 1);
    CHECK(parsed.rows.front().front() == "SBER");
    CHECK(parsed.rows.front()[2] == "25.5");
    CHECK_FALSE(parse_reference(dividend, make(fields, 2001)).valid);
    CHECK_FALSE(parse_reference(dividend, make({"invalid", 3, "SBER", "RUB"})).valid);
    CHECK_FALSE(parse_reference(dividend, make({"2024-01-01", -3, "SBER", "RUB"})).valid);
    CHECK_FALSE(parse_reference(dividend, make({"2024-01-01", 3, "https://other", "RUB"})).valid);
    CHECK_FALSE(parse_reference(dividend, make({"2024-01-01", 3, "SBER"})).valid);
    columns[3] = "value";
    CHECK_FALSE(parse_reference(dividend, make(fields)).valid);
    for (
        const auto &fixture : std::vector<std::pair<Reference, QByteArray>>{
            {Reference::Splits,
             R"({"splits":{"columns":["secid","tradedate","before","after"],"data":[["TEST","2024-01-01",1,10]]}})"},
            {Reference::Government,
             R"({"securities":{"columns":["SECID","SHORTNAME","MATDATE","COUPONVALUE","NEXTCOUPON","FACEUNIT"],"data":[["TEST","OFZ","2030-01-01",25,"2027-01-01","SUR"]]}})"},
            {Reference::Funds,
             R"({"securities":{"columns":["SECID","SHORTNAME","LOTSIZE","MINSTEP","CURRENCYID"],"data":[["TEST","FUND",1,0.01,"SUR"]]}})"}}) {
        const auto payload = QJsonDocument::fromJson(fixture.second);
        CHECK(parse_reference(fixture.first, payload).valid);
        std::mt19937 random(42);
        for (int i = 0; i < 250; ++i) {
            auto input = fixture.second;
            input[int(random() % input.size())] = char(random() % 256);
            const auto mutated = parse_reference(fixture.first, QJsonDocument::fromJson(input));
            if (mutated.valid)
                for (const auto &r : mutated.rows)
                    CHECK(r.size() == mutated.labels.size());
            else
                CHECK(mutated.rows.isEmpty());
        }
    }
}
} // namespace
