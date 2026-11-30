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
 * The mail window's side of the sync daemon.
 */

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDebug>
#include <QJsonDocument>
#include <QProcess>

#include "src/utils/background_sync/background_sync.h"
#include "src/utils/daemon_client/daemon_client.h"

namespace gxde {
namespace mail {
namespace utils {
namespace {

// How long the daemon gets to come up.
constexpr int kStartTimeoutMs = 15 * 1000;

}  // namespace

DaemonClient::DaemonClient(QObject* parent) : QObject(parent) {
  QDBusConnection bus = QDBusConnection::sessionBus();
  const QString service = QString::fromLatin1(kDaemonService);
  const QString path = QString::fromLatin1(kDaemonPath);
  const QString interface = QString::fromLatin1(kDaemonInterface);
  bus.connect(service, path, interface, QStringLiteral("MailChanged"), this,
              SLOT(OnMailChanged(QString)));
  bus.connect(service, path, interface, QStringLiteral("ErrorsChanged"), this,
              SLOT(OnErrorsChanged()));
  bus.connect(service, path, interface, QStringLiteral("SendFinished"), this,
              SLOT(OnSendFinished(QString, bool, QString)));
  bus.connect(service, path, interface, QStringLiteral("TaskFinished"), this,
              SLOT(OnTaskFinished(QString, bool, QString)));

  watcher_.setConnection(bus);
  watcher_.addWatchedService(service);
  watcher_.setWatchMode(QDBusServiceWatcher::WatchForRegistration);
  connect(&watcher_, &QDBusServiceWatcher::serviceRegistered, this, [this]() {
    start_timeout_.stop();
    for (const QDBusMessage& call : std::exchange(waiting_, {})) {
      Dispatch(call);
    }
    emit connected();
  });

  start_timeout_.setSingleShot(true);
  start_timeout_.setInterval(kStartTimeoutMs);
  connect(&start_timeout_, &QTimer::timeout, this, [this]() {
    for (const QDBusMessage& call : std::exchange(waiting_, {})) {
      FailCall(call, tr("The GXDE Mail daemon did not start."));
    }
  });
}

bool DaemonClient::IsRunning() const {
  return QDBusConnection::sessionBus().interface()->isServiceRegistered(
      QString::fromLatin1(kDaemonService));
}

void DaemonClient::EnsureRunning() {
  if (IsRunning() || start_timeout_.isActive()) {
    return;
  }
  const QString program = BackgroundSync::DaemonProgram();
  qInfo().noquote() << "Starting" << program;
  if (!QProcess::startDetached(program, {})) {
    qWarning().noquote() << "Could not start" << program;
  }
  start_timeout_.start();
}

void DaemonClient::Refresh() { Call(NewCall(QStringLiteral("Refresh"))); }

void DaemonClient::FetchBodies(const QString& account_id,
                               const QStringList& ids) {
  QDBusMessage call = NewCall(QStringLiteral("FetchBodies"));
  call << account_id << ids;
  Call(call);
}

void DaemonClient::Send(const QString& request_id, const QString& account_id,
                        const QJsonObject& message) {
  QDBusMessage call = NewCall(QStringLiteral("Send"));
  call << request_id << account_id
       << QString::fromUtf8(
              QJsonDocument(message).toJson(QJsonDocument::Compact));
  Call(call);
}

void DaemonClient::QueueTask(const QString& request_id,
                             const QString& account_id,
                             const QJsonObject& task) {
  QDBusMessage call = NewCall(QStringLiteral("QueueTask"));
  call << request_id << account_id
       << QString::fromUtf8(QJsonDocument(task).toJson(QJsonDocument::Compact));
  Call(call);
}

void DaemonClient::ReloadAccounts() {
  Call(NewCall(QStringLiteral("ReloadAccounts")));
}

void DaemonClient::ReloadAccountsAndWait(int timeout_ms) {
  if (!IsRunning()) {
    return;
  }
  const QDBusMessage reply = QDBusConnection::sessionBus().call(
      NewCall(QStringLiteral("ReloadAccounts")), QDBus::Block, timeout_ms);
  if (reply.type() == QDBusMessage::ErrorMessage) {
    qWarning().noquote() << "The daemon did not reload the accounts:"
                         << reply.errorMessage();
  }
}

QVariantMap DaemonClient::Errors() {
  QDBusConnection bus = QDBusConnection::sessionBus();
  if (!bus.interface()->isServiceRegistered(
          QString::fromLatin1(kDaemonService))) {
    return {};
  }
  const QDBusMessage reply =
      bus.call(NewCall(QStringLiteral("Errors")), QDBus::Block, 3000);
  if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
    return {};
  }
  return qdbus_cast<QVariantMap>(reply.arguments().first());
}

void DaemonClient::OnMailChanged(const QString& account_id) {
  emit mailChanged(account_id);
}

void DaemonClient::OnErrorsChanged() { emit errorsChanged(); }

void DaemonClient::OnSendFinished(const QString& request_id, bool sent,
                                  const QString& error) {
  emit sendFinished(request_id, sent, error);
}

void DaemonClient::OnTaskFinished(const QString& request_id, bool done,
                                  const QString& error) {
  emit taskFinished(request_id, done, error);
}

QDBusMessage DaemonClient::NewCall(const QString& method) {
  return QDBusMessage::createMethodCall(QString::fromLatin1(kDaemonService),
                                        QString::fromLatin1(kDaemonPath),
                                        QString::fromLatin1(kDaemonInterface),
                                        method);
}

void DaemonClient::Call(const QDBusMessage& call) {
  if (IsRunning()) {
    Dispatch(call);
    return;
  }
  waiting_.append(call);
  EnsureRunning();
}

void DaemonClient::Dispatch(const QDBusMessage& call) {
  auto* watcher = new QDBusPendingCallWatcher(
      QDBusConnection::sessionBus().asyncCall(call), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this,
          [this, watcher, call]() {
            watcher->deleteLater();
            if (watcher->isError()) {
              qWarning().noquote() << "The daemon did not take" << call.member()
                                   << watcher->error().message();
              FailCall(call, tr("Could not reach the GXDE Mail daemon: %1")
                                 .arg(watcher->error().message()));
            }
          });
}

void DaemonClient::FailCall(const QDBusMessage& call, const QString& error) {
  if (call.arguments().isEmpty()) {
    return;
  }
  const QString request_id = call.arguments().first().toString();
  if (call.member() == QStringLiteral("Send")) {
    emit sendFinished(request_id, false, error);
  } else if (call.member() == QStringLiteral("QueueTask")) {
    emit taskFinished(request_id, false, error);
  }
}

}  // namespace utils
}  // namespace mail
}  // namespace gxde
