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

#include "src/utils/mailsync_handler/goa_token_server/goa_token_server.h"

#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QTcpSocket>
#include <QUuid>
#include <utility>

namespace gxde {
namespace mail {
namespace utils {

GoaTokenServer::GoaTokenServer(TokenProvider provider, QObject* parent)
    : QObject(parent),
      provider_(std::move(provider)),
      path_(QStringLiteral("/token/") +
            QUuid::createUuid().toString(QUuid::WithoutBraces)) {
  connect(&server_, &QTcpServer::newConnection, this,
          &GoaTokenServer::OnNewConnection);
}

GoaTokenServer::~GoaTokenServer() {
  server_.close();
  // The sockets are children of server_, which buffers_ does not outlive:
  // deleted with server_, they would report the disconnect to a slot that
  // removes them from the destroyed buffers_.  That includes sockets already
  // answered and out of buffers_ but still closing.  Delete them first,
  // unheard.
  const QList<QTcpSocket*> sockets =
      server_.findChildren<QTcpSocket*>(Qt::FindDirectChildrenOnly);
  for (QTcpSocket* socket : sockets) {
    socket->disconnect(this);
    delete socket;
  }
}

bool GoaTokenServer::Start(QString* error) {
  if (!server_.listen(QHostAddress::LocalHost, 0)) {
    if (error != nullptr) {
      *error = server_.errorString();
    }
    return false;
  }
  url_ = QStringLiteral("http://127.0.0.1:%1%2")
             .arg(server_.serverPort())
             .arg(path_);
  return true;
}

QString GoaTokenServer::url() const { return url_; }

void GoaTokenServer::OnNewConnection() {
  while (server_.hasPendingConnections()) {
    QTcpSocket* socket = server_.nextPendingConnection();
    if (socket == nullptr) {
      continue;
    }
    buffers_.insert(socket, QByteArray());
    connect(socket, &QTcpSocket::readyRead, this,
            [this, socket]() { OnReadyRead(socket); });
    connect(socket, &QTcpSocket::disconnected, this, [this, socket]() {
      buffers_.remove(socket);
      socket->deleteLater();
    });
  }
}

void GoaTokenServer::OnReadyRead(QTcpSocket* socket) {
  auto buffer_it = buffers_.find(socket);
  if (buffer_it == buffers_.end()) {
    return;
  }

  buffer_it.value() += socket->readAll();
  if (!buffer_it.value().contains("\r\n\r\n")) {
    return;
  }

  const QByteArray request_line =
      buffer_it.value().left(buffer_it.value().indexOf("\r\n"));
  const QList<QByteArray> parts = request_line.split(' ');
  if (parts.size() < 2 || parts.at(0) != "POST" ||
      parts.at(1) != path_.toUtf8()) {
    RespondError(socket, 404, QStringLiteral("not found"));
    return;
  }

  int expires_in = 0;
  const QString token = provider_ ? provider_(&expires_in) : QString();
  if (token.isEmpty()) {
    RespondError(socket, 502, QStringLiteral("GOA did not return a token"));
    return;
  }
  Respond(socket, token, expires_in);
}

void GoaTokenServer::Respond(QTcpSocket* socket, const QString& token,
                             int expires_in) {
  int ttl = expires_in > 0 ? expires_in : 3600;
  bool has_override = false;
  const int override_ttl =
      qEnvironmentVariableIntValue("GXDE_MAILSYNC_TOKEN_TTL", &has_override);
  if (has_override && override_ttl > 0) {
    ttl = override_ttl;
  }

  QJsonObject body;
  body.insert(QStringLiteral("access_token"), token);
  body.insert(QStringLiteral("expires_in"), ttl);
  const QByteArray payload = QJsonDocument(body).toJson(QJsonDocument::Compact);

  QByteArray response = "HTTP/1.1 200 OK\r\n";
  response += "Content-Type: application/json\r\n";
  response += "Content-Length: ";
  response += QByteArray::number(static_cast<int>(payload.size()));
  response += "\r\nConnection: close\r\n\r\n";
  response += payload;

  socket->write(response);
  socket->disconnectFromHost();
  buffers_.remove(socket);
}

void GoaTokenServer::RespondError(QTcpSocket* socket, int status,
                                  const QString& error) {
  QJsonObject body;
  body.insert(QStringLiteral("error"), error);
  const QByteArray payload = QJsonDocument(body).toJson(QJsonDocument::Compact);

  QByteArray response = status == 404 ? "HTTP/1.1 404 Not Found\r\n"
                                      : "HTTP/1.1 502 Bad Gateway\r\n";
  response += "Content-Type: application/json\r\n";
  response += "Content-Length: ";
  response += QByteArray::number(static_cast<int>(payload.size()));
  response += "\r\nConnection: close\r\n\r\n";
  response += payload;

  socket->write(response);
  socket->disconnectFromHost();
  buffers_.remove(socket);
}

}  // namespace utils
}  // namespace mail
}  // namespace gxde
