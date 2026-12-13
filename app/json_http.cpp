#include "json_http.hpp"
#include "moex_tls.hpp"
#include <QDateTime>
#include <QCoreApplication>
#include <QJsonParseError>
#include <QPointer>
#include <QTimer>
#include <algorithm>
#include <memory>
namespace live {
bool offline_mode() {
    return QCoreApplication::instance() && QCoreApplication::instance()->property("qplOffline").toBool();
}
namespace {
class OfflineReply final : public QNetworkReply {
public:
    explicit OfflineReply(QObject *owner) : QNetworkReply(owner) {
        QTimer::singleShot(0, this, [this] { finish(ContentAccessDenied); });
    }
    void abort() override { finish(OperationCanceledError); }
protected:
    qint64 readData(char *, qint64) override { return -1; }
private:
    void finish(NetworkError error) {
        if (isFinished()) return;
        setError(error, QStringLiteral("Offline"));
        setFinished(true);
        emit finished();
    }
};
}
QNetworkReply* request_json(QNetworkAccessManager& network, QNetworkRequest request,
    QObject* context, std::function<void(HttpResult)> completed,
    const QByteArray& body, HttpLimits limits) {
    limits.bytes = std::clamp<qint64>(limits.bytes, 32, 2 * 1024 * 1024);
    limits.deadline_ms = std::clamp(limits.deadline_ms, 20, 30000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setRawHeader("Accept", "application/json");
    request.setRawHeader("User-Agent", "QuantPriceLive/4 educational");
    // The ISS client polls small public responses. On Windows, disable HTTP/2 negotiation
    // for this host to avoid involving ALPN when connecting through Schannel.
#ifdef Q_OS_WIN
    if (request.url().scheme() == QStringLiteral("https") &&
        request.url().host() == QStringLiteral("iss.moex.com")) {
        request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    }
#endif
    request.setTransferTimeout(0); // One explicit absolute deadline owns timeout classification.
    if (!body.isEmpty()) request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    const bool blocked = offline_mode();
    if (!blocked) configure_moex_tls(request);
    auto* reply = blocked ? static_cast<QNetworkReply *>(new OfflineReply(&network))
                          : body.isEmpty() ? network.get(request) : network.post(request, body);
    reply->setReadBufferSize(limits.bytes + 1);
    struct State {
        QByteArray bytes;
        HttpResult::Error error = HttpResult::Error::None;
        QList<QSslError::SslError> tls_errors;
    };
    auto state = std::make_shared<State>();
    if (blocked) state->error = HttpResult::Error::Offline;
    QObject::connect(reply, &QNetworkReply::sslErrors, reply, [state](const QList<QSslError>& errors) {
        for (const auto& error : errors) {
            const auto code = error.error();
            if (code != QSslError::NoError && state->tls_errors.size() < 8 && !state->tls_errors.contains(code))
                state->tls_errors.append(code);
        }
        // Qt rejects these errors through its normal certificate verification.
    });
    auto consume = [reply, state, limits] {
        if (state->bytes.size() + reply->bytesAvailable() > limits.bytes) {
            state->error = HttpResult::Error::TooLarge;
            reply->abort();
            return;
        }
        state->bytes.append(reply->readAll());
    };
    QObject::connect(reply, &QNetworkReply::metaDataChanged, reply, [reply, state, limits] {
        if (reply->header(QNetworkRequest::ContentLengthHeader).toLongLong() > limits.bytes) {
            state->error = HttpResult::Error::TooLarge;
            reply->abort();
        }
    });
    QObject::connect(reply, &QIODevice::readyRead, reply, consume);
    // An absolute deadline also stops a peer that sends one byte forever.
    QTimer::singleShot(limits.deadline_ms, reply, [reply, state] {
        if (!reply->isFinished()) { state->error = HttpResult::Error::Timeout; reply->abort(); }
    });
    QPointer<QObject> owner(context);
    const auto cancelled = QObject::connect(context, &QObject::destroyed, reply, [reply] { reply->abort(); });
    QObject::connect(reply, &QNetworkReply::finished, reply,
        [reply, state, consume, owner, completed = std::move(completed), cancelled] {
        QObject::disconnect(cancelled);
        HttpResult result;
        result.network_error = reply->error();
        result.tls_errors = state->tls_errors;
        result.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        bool numeric = false;
        int retry = reply->rawHeader("Retry-After").toInt(&numeric);
        if (!numeric) {
            const auto date = QDateTime::fromString(QString::fromLatin1(reply->rawHeader("Retry-After")), Qt::RFC2822Date);
            retry = date.isValid() ? static_cast<int>(QDateTime::currentDateTimeUtc().secsTo(date)) : 0;
        }
        result.retry_after_seconds = std::clamp(retry, 0, 300);
        result.error = state->error;
        if (result.error == HttpResult::Error::None) {
            if (result.status >= 300 && result.status < 400) result.error = HttpResult::Error::Redirect;
            else if (result.status && (result.status < 200 || result.status >= 300)) result.error = HttpResult::Error::Http;
            else if (reply->error() == QNetworkReply::OperationCanceledError) result.error = HttpResult::Error::Cancelled;
            else if (reply->error() != QNetworkReply::NoError) result.error = HttpResult::Error::Network;
            else {
                consume(); result.error = state->error;
                if (result.error == HttpResult::Error::None) {
                    QJsonParseError parse;
                    result.document = QJsonDocument::fromJson(state->bytes, &parse);
                    if (parse.error != QJsonParseError::NoError || result.document.isNull()) result.error = HttpResult::Error::InvalidJson;
                }
            }
        }
        reply->deleteLater();
        if (owner) completed(std::move(result));
    });
    return reply;
}
namespace {
QString tls_error_text(const QList<QSslError::SslError>& errors) {
    for (const auto error : errors) {
        switch (error) {
        case QSslError::HostNameMismatch:
            return QStringLiteral("TLS • имя сервера не совпадает с сертификатом (SSL %1).").arg(int(error));
        case QSslError::CertificateExpired:
        case QSslError::CertificateNotYetValid:
            return QStringLiteral("TLS • сертификат вне срока действия. Проверьте дату и время Windows (SSL %1).").arg(int(error));
        case QSslError::CertificateRevoked:
            return QStringLiteral("TLS • сертификат отозван (SSL %1).").arg(int(error));
        default:
            break;
        }
    }
    for (const auto error : errors) {
        switch (error) {
        case QSslError::UnableToGetIssuerCertificate:
        case QSslError::UnableToGetLocalIssuerCertificate:
        case QSslError::UnableToVerifyFirstCertificate:
        case QSslError::SelfSignedCertificate:
        case QSslError::SelfSignedCertificateInChain:
        case QSslError::CertificateUntrusted:
            return QStringLiteral("TLS • цепочка сертификатов не подтверждена (SSL %1).").arg(int(error));
        case QSslError::NoSslSupport:
            return QStringLiteral("TLS • в этой сборке недоступна поддержка TLS (SSL %1).").arg(int(error));
        default:
            break;
        }
    }
    if (!errors.isEmpty())
        return QStringLiteral("TLS • ошибка проверки сертификата (SSL %1).").arg(int(errors.front()));
    return QStringLiteral("TLS • соединение оборвалось при согласовании, подробностей о сертификате нет (Qt 6).");
}
}
QString http_error_text(const HttpResult& r) {
    if (r.status == 429) return QStringLiteral("HTTP 429 • превышен лимит запросов источника.");
    if (r.status == 401 || r.status == 403)
        return QStringLiteral("HTTP %1 • источник ограничил доступ.").arg(r.status);
    if (r.status == 407)
        return QStringLiteral("HTTP 407 • прокси требует авторизацию.");
    if (r.error == HttpResult::Error::Http)
        return r.status >= 500
                   ? QStringLiteral("HTTP %1 • сервер или промежуточный шлюз не обработал запрос.").arg(r.status)
                   : QStringLiteral("HTTP %1 • источник отклонил запрос.").arg(r.status);
    switch (r.error) {
    case HttpResult::Error::Timeout: return QStringLiteral("Источник не ответил вовремя. Можно повторить запрос.");
    case HttpResult::Error::TooLarge: return QStringLiteral("Ответ превышает безопасный размер и отклонён.");
    case HttpResult::Error::InvalidJson: return QStringLiteral("Источник вернул некорректный JSON.");
    case HttpResult::Error::Redirect: return QStringLiteral("HTTP %1 • перенаправление отклонено.").arg(r.status);
    case HttpResult::Error::Offline: return QStringLiteral("Включён автономный режим. Запустите приложение без --offline для доступа к сети.");
    case HttpResult::Error::Cancelled: return QStringLiteral("Запрос отменён.");
    case HttpResult::Error::Network:
        // Show a fixed description and Qt code. Backend error strings can contain private proxy details.
        switch (r.network_error) {
        case QNetworkReply::HostNotFoundError:
            return QStringLiteral("DNS • не удалось найти адрес сервера (Qt %1).").arg(int(r.network_error));
        case QNetworkReply::SslHandshakeFailedError:
            return tls_error_text(r.tls_errors);
        case QNetworkReply::ConnectionRefusedError:
            return QStringLiteral("Сервер отказал в соединении (Qt %1).").arg(int(r.network_error));
        case QNetworkReply::RemoteHostClosedError:
            return QStringLiteral("Сервер закрыл соединение (Qt %1).").arg(int(r.network_error));
        case QNetworkReply::TimeoutError:
            return QStringLiteral("Сетевой тайм-аут (Qt %1).").arg(int(r.network_error));
        case QNetworkReply::ProxyConnectionRefusedError:
        case QNetworkReply::ProxyConnectionClosedError:
        case QNetworkReply::ProxyNotFoundError:
        case QNetworkReply::ProxyTimeoutError:
        case QNetworkReply::ProxyAuthenticationRequiredError:
        case QNetworkReply::UnknownProxyError:
            return QStringLiteral("Ошибка соединения через прокси (Qt %1).").arg(int(r.network_error));
        case QNetworkReply::ProtocolFailure:
            return QStringLiteral("Ошибка протокола HTTP (Qt %1).").arg(int(r.network_error));
        default:
            return QStringLiteral("Сетевая ошибка (Qt %1).").arg(int(r.network_error));
        }
    case HttpResult::Error::None:
        return {};
    }
    return QStringLiteral("Неизвестная ошибка подключения.");
}
}
