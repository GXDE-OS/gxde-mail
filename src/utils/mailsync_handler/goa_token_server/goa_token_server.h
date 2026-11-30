/* Copyright (C) 2026 CharOfString <root@charofstring.cc>
 *
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 * FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
 * details.
 *
 * You should have received a copy of the GNU General Public License along with
 * this program. If not, see <https://www.gnu.org/licenses/>.
 * -----------------------------------------------------------------------------
 * Serves fresh GOA OAuth2 access tokens to MailSync over localhost.
 */

#ifndef SRC_UTILS_MAILSYNC_HANDLER_GOA_TOKEN_SERVER_H_
#define SRC_UTILS_MAILSYNC_HANDLER_GOA_TOKEN_SERVER_H_

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QString>
#include <QTcpServer>
#include <functional>

class QTcpSocket;

namespace gxde {
namespace mail {
namespace utils {

/**
 * @brief A tiny localhost HTTP endpoint that MailSync can refresh tokens from.
 *
 * MailSync normally refreshes OAuth2 tokens against Google/Microsoft. For GOA
 * accounts the host application owns the refresh token, so MailSync is pointed
 * at this endpoint instead and asks GOA for a fresh access token whenever its
 * cached token is about to expire.
 */
class GoaTokenServer : public QObject {
 public:
  using TokenProvider = std::function<QString(int* expires_in)>;

  explicit GoaTokenServer(TokenProvider provider, QObject* parent = nullptr);
  ~GoaTokenServer() override;

  /**
   * @brief Starts listening on a random localhost port.
   * @param error Optional error output.
   * @return @c true on success.
   */
  bool Start(QString* error);

  /**
   * @return The URL MailSync should use as its OAuth token endpoint.
   */
  QString url() const;

 private:
  void OnNewConnection();
  void OnReadyRead(QTcpSocket* socket);
  void Respond(QTcpSocket* socket, const QString& token, int expires_in);
  void RespondError(QTcpSocket* socket, int status, const QString& error);

  QTcpServer server_;
  TokenProvider provider_;
  QString path_;
  QString url_;
  QHash<QTcpSocket*, QByteArray> buffers_;
};

}  // namespace utils
}  // namespace mail
}  // namespace gxde

#endif  // SRC_UTILS_MAILSYNC_HANDLER_GOA_TOKEN_SERVER_H_
