#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <stdexcept>
#include <vector>

namespace econ {
using Row = std::array<double, 3>;
using M = std::array<Row, 3>;
using Rows = std::vector<Row>;
inline M transpose(const M &x) {
    M y{};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            y[i][j] = x[j][i];
    return y;
}
inline double product(const Row &a, const Row &b) {
    return std::inner_product(a.begin(), a.end(), b.begin(), 0.);
}
inline M multiply(const M &a, const M &b) {
    const auto t = transpose(b);
    M result{};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            result[i][j] = product(a[i], t[j]);
    return result;
}
inline M cross(const Rows &x, const Rows &y) {
    M result{};
    for (std::size_t k = 0; k < x.size(); k++)
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++)
                result[i][j] += x[k][i] * y[k][j] / x.size();
    return result;
}
inline void center(Rows &x) {
    Row mean{};
    for (auto &v : x)
        for (int j = 0; j < 3; j++)
            mean[j] += v[j] / x.size();
    for (auto &v : x)
        for (int j = 0; j < 3; j++)
            v[j] -= mean[j];
}
inline M lower(const M &s) {
    M l{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j <= i; ++j) {
            double v = s[i][j];
            for (int k = 0; k < j; ++k)
                v -= l[i][k] * l[j][k];
            if (i == j) {
                if (v <= std::max(1e-20, 1e-11 * s[i][i]))
                    throw std::invalid_argument("Singular covariance");
                l[i][j] = std::sqrt(v);
            } else
                l[i][j] = v / l[j][j];
        }
    return l;
}
inline M invert_lower(const M &l) {
    M out{};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j <= i; j++) {
            double v = i == j ? 1 : 0;
            for (int k = 0; k < i; k++)
                v -= l[i][k] * out[k][j];
            out[i][j] = v / l[i][i];
        }
    return out;
}
inline M regress(const Rows &y, const Rows &x) {
    const auto u = invert_lower(lower(cross(x, x)));
    return multiply(cross(y, x), multiply(transpose(u), u));
}
inline Rows residuals(Rows y, const Rows &x, const M &b) {
    for (std::size_t t = 0; t < y.size(); ++t)
        for (int i = 0; i < 3; i++)
            y[t][i] -= product(b[i], x[t]);
    return y;
}
struct Spectrum {
    Row values;
    M vectors;
};
inline Spectrum eigen(M s) {
    M v{};
    for (int i = 0; i < 3; ++i)
        v[i][i] = 1;
    for (int pass = 0; pass < 60; ++pass) {
        int a = 0, b = 1;
        for (int i = 0; i < 3; i++)
            for (int j = i + 1; j < 3; j++)
                if (std::abs(s[i][j]) > std::abs(s[a][b])) {
                    a = i;
                    b = j;
                }
        if (std::abs(s[a][b]) < 1e-14)
            break;
        const double angle = .5 * std::atan2(2 * s[a][b], s[a][a] - s[b][b]);
        M rot{};
        rot[3 - a - b][3 - a - b] = 1;
        rot[a][a] = rot[b][b] = std::cos(angle);
        rot[b][a] = std::sin(angle);
        rot[a][b] = -rot[b][a];
        s = multiply(transpose(rot), multiply(s, rot));
        v = multiply(v, rot);
    }
    std::array<int, 3> order{0, 1, 2};
    std::sort(order.begin(), order.end(), [&](int i, int j) { return s[i][i] > s[j][j]; });
    Spectrum out{};
    for (int k = 0; k < 3; k++) {
        out.values[k] = s[order[k]][order[k]];
        out.vectors[k] = transpose(v)[order[k]];
    }
    return out;
}
struct System {
    M coefficients{};
    Row trace{}, beta{}, loadings{}, pca{}, variance_share{};
    std::vector<Row> impulses;
    double granger = 0, p = 0;
};
// Input: aligned log price levels from the training prefix only.
inline System fit(const Rows &log_price) {
    if (log_price.size() < 32)
        throw std::invalid_argument("Short VAR");
    Rows x, y, levels;
    for (std::size_t i = 2; i < log_price.size(); i++) {
        Row a{}, b{};
        for (int j = 0; j < 3; j++) {
            a[j] = log_price[i - 1][j] - log_price[i - 2][j];
            b[j] = log_price[i][j] - log_price[i - 1][j];
        }
        x.push_back(a);
        y.push_back(b);
        levels.push_back(log_price[i - 1]);
    }
    center(x);
    center(y);
    center(levels);
    System out;
    out.coefficients = regress(y, x);
    const auto errors = residuals(y, x, out.coefficients);
    const auto xx = cross(x, x), yy = cross(y, y), yx = cross(y, x), ee = cross(errors, errors);
    const double restricted = yy[0][0] - yx[0][0] * yx[0][0] / xx[0][0];
    const double df = double(x.size()) - 4;
    if (ee[0][0] < 1e-20)
        throw std::invalid_argument("Zero residual");
    out.granger = std::max(0., (restricted / ee[0][0] - 1) * df / 2);
    out.p = std::pow(1 + 2 * out.granger / df, -df / 2);
    // Finite-horizon Cholesky responses, in user-selected order.
    M impact = lower(ee);
    for (auto &r : impact)
        for (auto &v : r)
            v *= std::sqrt(x.size() / df);
    for (int k = 0; k <= 5; k++) {
        out.impulses.push_back(impact[0]);
        if (k < 5)
            for (int j = 0; j < 3; j++)
                out.variance_share[j] += impact[0][j] * impact[0][j];
        impact = multiply(out.coefficients, impact);
    }
    const double sum = std::accumulate(out.variance_share.begin(), out.variance_share.end(), 0.);
    for (auto &v : out.variance_share)
        v /= sum;
    M corr{};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            corr[i][j] = yy[i][j] / std::sqrt(yy[i][i] * yy[j][j]);
    out.pca = eigen(corr).values;
    for (auto &v : out.pca)
        v /= 3;
    // Johansen, constant and one lag in differences. Whiten both residual blocks.
    const auto rk = residuals(levels, x, regress(levels, x));
    const auto uk = invert_lower(lower(cross(rk, rk))), u0 = invert_lower(lower(ee));
    const auto k = multiply(uk, multiply(cross(rk, errors), transpose(u0)));
    const auto eig = eigen(multiply(k, transpose(k)));
    double trace = 0;
    for (int j = 2; j >= 0; j--) {
        if (eig.values[j] >= 1 - 1e-12)
            throw std::invalid_argument("Degenerate eigenvalue");
        trace -= x.size() * std::log1p(-std::max(0., eig.values[j]));
        out.trace[j] = trace;
    }
    for (int j = 0; j < 3; j++)
        out.beta[j] = product(transpose(uk)[j], eig.vectors[0]);
    const double scale = out.beta[0];
    if (std::abs(scale) < 1e-12)
        throw std::invalid_argument("Cannot normalize");
    for (auto &v : out.beta)
        v /= scale;
    double denom = 0;
    for (std::size_t i = 0; i < x.size(); i++) {
        const double value = product(rk[i], out.beta);
        denom += value * value;
        for (int j = 0; j < 3; j++)
            out.loadings[j] += errors[i][j] * value;
    }
    for (auto &v : out.loadings)
        v /= denom;
    return out;
}
} // namespace econ
