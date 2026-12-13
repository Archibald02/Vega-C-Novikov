#include "moex_tls.hpp"
#include "moex_root_certificate.hpp"

#include <QCryptographicHash>
#include <QSslConfiguration>
#include <QSslSocket>

namespace live {
void configure_moex_tls(QNetworkRequest &request) {
    const auto url = request.url();
    if (url.scheme() != QStringLiteral("https") || url.host() != QStringLiteral("iss.moex.com") ||
        url.port(443) != 443 || !url.userInfo().isEmpty()) {
        return;
    }

    static const QSslCertificate root = [] {
        const QSslCertificate candidate(QByteArray(moex_root_pem), QSsl::Pem);
        const auto expected = QByteArrayLiteral("d26d2d0231b7c39f92cc738512ba54103519e4405d68b5bd703e9788ca8ecf31");
        if (candidate.isNull() || candidate.digest(QCryptographicHash::Sha256).toHex() != expected) {
            return QSslCertificate{};
        }
        return candidate;
    }();
    if (root.isNull()) {
        return;
    }

    auto tls = request.sslConfiguration();
    if (!tls.caCertificates().contains(root)) {
        tls.addCaCertificate(root);
    }
    tls.setPeerVerifyMode(QSslSocket::VerifyPeer);
    request.setSslConfiguration(tls);
}
}
