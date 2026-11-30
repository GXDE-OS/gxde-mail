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
 * Keeps one account in sync: runs MailSync for it as long as the daemon runs.
 */

#ifndef SRC_MAIL_DAEMON_ACCOUNT_SYNC_ACCOUNT_SYNC_H_
#define SRC_MAIL_DAEMON_ACCOUNT_SYNC_ACCOUNT_SYNC_H_

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <memory>

#include "src/models/account_configuration/account_info.h"
#include "src/utils/mailsync_handler/goa_token_server/goa_token_server.h"
#include "src/utils/mailsync_handler/mailsync_handler.h"

namespace gxde {
namespace mail {
namespace daemon {

// A message that came into the inbox, to tell of.
struct NewMessage {
  QString id;
  QString from_name;
  QString from_email;
  QString subject;
  QString snippet;
  qint64 date = 0;
};

/**
 * @brief Runs MailSync for one account and talks to it.
 *
 * MailSync keeps the account's database in step with the server: it idles on
 * the inbox and syncs the other folders now and then.  Its output tells of
 * every change, from which this finds the new messages, and of the tasks it
 * was given, such as sending a message.  When MailSync stops, it is started
 * again after a while, longer each time it stops soon after starting.
 */
class AccountSync : public QObject {
  Q_OBJECT

 public:
  explicit AccountSync(const models::AccountInfo& account,
                       QObject* parent = nullptr);
  ~AccountSync() override;

  const models::AccountInfo& account() const;
  // What keeps the account from syncing, said for the person; empty while it
  // syncs.
  QString error() const;
  // Messages are being sent, or tasks wait for the server.
  bool sending() const;

  void Start();
  // Stops MailSync, giving it a moment to finish; messages not sent yet fail.
  void Stop();
  // Syncs now, e.g. after the computer woke up or when asked to.
  void Wake();
  // Fetches the bodies of these messages from the server.
  void FetchBodies(const QStringList& ids);
  // Sends a message; sendFinished() tells how it went.
  void Send(const QString& request_id, const utils::MailsyncOutgoing& message);
  /**
   * @brief Queues a MailSync task on the account's folders, labels or
   *        messages; taskFinished() tells how it went.
   *
   * @param task A ChangeLabelsTask, ChangeFolderTask, SyncbackCategoryTask or
   *        DestroyCategoryTask, with its own fields; its ID, account and
   *        status are added.
   */
  void QueueTask(const QString& request_id, QJsonObject task);

 signals:
  // The account's mail changed in its database.
  void mailChanged();
  void errorChanged();
  void messagesArrived(const QList<gxde::mail::daemon::NewMessage>& messages);
  void sendFinished(const QString& request_id, bool sent, const QString& error);
  void taskFinished(const QString& request_id, bool done, const QString& error);

 private:
  enum class State { kStopped, kMigrating, kSyncing, kWaiting };

  struct PendingSend {
    QString request_id;
    QStringList staged_dirs;
    QElapsedTimer started;
    // MailSync began handing the message to the server: it may be sent.
    bool handed_over = false;
    // The outcome is told; the task is kept until MailSync calls it off.
    bool reported = false;
  };

  QProcess* NewProcess();
  void StartMigrate();
  void StartSync();
  void OnFinished(int exit_code, QProcess::ExitStatus status);
  void OnStandardOutput();
  void HandleLine(const QByteArray& line);
  void HandleTasks(const QJsonArray& models);
  void HandleMessages(const QJsonArray& models);
  bool IsAccountAddress(const QString& email) const;
  // Whether the account is among the message's To, Cc or Bcc.
  bool IsAddressedToAccount(const QJsonObject& model) const;
  void HandleFolders(const QJsonArray& models);
  void FailUnsent(const QString& error);
  void CheckSends();
  void FailSend(const QString& task_id, const QString& error);
  // MailSync stopped: tells of every send not told of yet.
  void AbandonSends();
  void ForgetSend(const QString& task_id);
  void Write(const QJsonObject& packet);
  void SetError(const QString& error);
  void ScheduleRestart();
  void ReadDatabase();

  models::AccountInfo account_;
  QString config_dir_;
  QString program_;
  std::unique_ptr<utils::GoaTokenServer> token_server_;
  QProcess* process_ = nullptr;
  State state_ = State::kStopped;
  QByteArray buffer_;
  QByteArray stderr_tail_;
  QString error_;
  QTimer restart_timer_;
  QTimer migrate_timer_;
  int restart_delay_ms_;
  QElapsedTimer running_;
  // Packets written once MailSync runs.
  QList<QByteArray> queued_;
  // By task ID.
  QHash<QString, PendingSend> sends_;
  // The request IDs of the queued tasks, by task ID.  MailSync keeps them
  // over a restart, and finishes them after it.
  QHash<QString, QString> tasks_;
  QTimer send_timer_;
  // The messages in the database, so that a message changing is not told of
  // as a new one.
  QSet<QString> known_;
  // Messages dated before this, in seconds, are old mail MailSync reaches as
  // it syncs further back.
  qint64 new_since_ = 0;
  QHash<QString, QString> folder_roles_;
};

}  // namespace daemon
}  // namespace mail
}  // namespace gxde

#endif  // SRC_MAIL_DAEMON_ACCOUNT_SYNC_ACCOUNT_SYNC_H_
