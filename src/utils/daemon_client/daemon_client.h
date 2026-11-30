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

#ifndef SRC_UTILS_DAEMON_CLIENT_DAEMON_CLIENT_H_
#define SRC_UTILS_DAEMON_CLIENT_DAEMON_CLIENT_H_

#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

namespace gxde {
namespace mail {
namespace utils {

/**
 * @brief Asks the sync daemon, gxde-mail-daemon, to sync, fetch and send,
 *        and passes on what it tells.
 *
 * The daemon is started when it does not run; calls made meanwhile wait for
 * it.
 */
class DaemonClient : public QObject {
  Q_OBJECT

 public:
  explicit DaemonClient(QObject* parent = nullptr);

  // Starts the daemon unless it runs.
  void EnsureRunning();
  bool IsRunning() const;

  void Refresh();
  void FetchBodies(const QString& account_id, const QStringList& ids);
  // sendFinished() tells how it went, also when the daemon cannot be reached.
  void Send(const QString& request_id, const QString& account_id,
            const QJsonObject& message);
  // A MailSync task on the account's folders, labels or messages;
  // taskFinished() tells how it went, also when the daemon cannot be reached.
  void QueueTask(const QString& request_id, const QString& account_id,
                 const QJsonObject& task);
  void ReloadAccounts();
  /**
   * @brief Has the daemon read the accounts again, and waits until it let go
   *        of those that are gone, so that their data can be removed.
   */
  void ReloadAccountsAndWait(int timeout_ms);

  /**
   * @brief What keeps each account from syncing, by account ID.
   *
   * Blocks for a moment; may be called on any thread.
   */
  static QVariantMap Errors();

 signals:
  void mailChanged(const QString& account_id);
  void errorsChanged();
  void sendFinished(const QString& request_id, bool sent, const QString& error);
  void taskFinished(const QString& request_id, bool done, const QString& error);
  // The daemon started, or started again: what it tells may differ.
  void connected();

 private slots:
  void OnMailChanged(const QString& account_id);
  void OnErrorsChanged();
  void OnSendFinished(const QString& request_id, bool sent,
                      const QString& error);
  void OnTaskFinished(const QString& request_id, bool done,
                      const QString& error);

 private:
  static QDBusMessage NewCall(const QString& method);
  // Calls the daemon, starting it first when it does not run.
  void Call(const QDBusMessage& call);
  void Dispatch(const QDBusMessage& call);
  // A Send or QueueTask call that could not be made fails.
  void FailCall(const QDBusMessage& call, const QString& error);

  QDBusServiceWatcher watcher_;
  QList<QDBusMessage> waiting_;
  QTimer start_timeout_;
};

}  // namespace utils
}  // namespace mail
}  // namespace gxde

#endif  // SRC_UTILS_DAEMON_CLIENT_DAEMON_CLIENT_H_
