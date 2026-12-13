#pragma once

#include <QNetworkRequest>

namespace live {
/** Add the verified MOEX trust root to the official ISS HTTPS request only. */
void configure_moex_tls(QNetworkRequest &request);
}
