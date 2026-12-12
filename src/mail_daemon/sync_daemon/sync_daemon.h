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
 * The sync daemon: keeps every account in sync, tells of new messages, and
 * does what the mail window asks of MailSync, over the session bus.
 */

#ifndef SRC_MAIL_DAEMON_SYNC_DAEMON_SYNC_DAEMON_H_
#define SRC_MAIL_DAEMON_SYNC_DAEMON_SYNC_DAEMON_H_

#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

#include <map>
#include <memory>
#include <vector>

#include "src/mail_daemon/account_sync/account_sync.h"
#include "src/models/account_configuration/account_info.h"
#include "src/utils/keyring_unlocker/keyring_unlocker.h"

namespace gxde {
namespace mail {
namespace daemon {

class SyncDaemon : public QObject, protected QDBusContext {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.gxde.Mail.Daemon")

 public:
  explicit SyncDaemon(QObject* parent = nullptr);
  ~SyncDaemon() override;

  /**
   * @brief Takes the daemon's name on the session bus and starts syncing.
   * @return False when another daemon has the name, or there is no bus.
   */
  bool Start(QString* error);

 public slots:
  // Syncs every account now.
  Q_SCRIPTABLE void Refresh();
  // Reads the accounts again; replies once MailSync let go of the accounts
  // that are gone, so that their data can be removed.
  Q_SCRIPTABLE void ReloadAccounts();
  Q_SCRIPTABLE void FetchBodies(const QString& account_id,
                                const QStringList& ids);
  // @p message_json: to, cc and bcc as lists of {name, email}, subject, html,
  // and attachments as a list of paths; for one that answers another, also
  // inlineImages as a list of {contentId, path, mimeType}, and
  // replyToMessageId or forwardedMessageId.  SendFinished tells how it went.
  Q_SCRIPTABLE void Send(const QString& request_id, const QString& account_id,
                         const QString& message_json);
  // Changes the account's folders, labels or messages on the server:
  // @p task_json is a MailSync task, see AccountSync::QueueTask().
  // TaskFinished tells how it went.
  Q_SCRIPTABLE void QueueTask(const QString& request_id,
                              const QString& account_id,
                              const QString& task_json);
  // What keeps each account from syncing, by account ID; accounts that sync
  // are left out.
  Q_SCRIPTABLE QVariantMap Errors() const;

 signals:
  Q_SCRIPTABLE void MailChanged(const QString& account_id);
  Q_SCRIPTABLE void ErrorsChanged();
  Q_SCRIPTABLE void SendFinished(const QString& request_id, bool sent,
                                 const QString& error);
  Q_SCRIPTABLE void TaskFinished(const QString& request_id, bool done,
                                 const QString& error);

 private slots:
  // ObjectManager signals of GNOME Online Accounts.
  void OnOnlineAccountsChanged(const QDBusMessage& message);
  // logind, before the computer sleeps and after it woke up.
  void OnPrepareForSleep(bool sleeping);
  // NetworkManager's connectivity.
  void OnNetworkStateChanged(uint state);
  void OnNotificationAction(uint id, const QString& action);
  void OnActivationToken(uint id, const QString& token);
  void OnNotificationClosed(uint id, uint reason);

 private:
  void StartReload();
  void ApplyAccounts(std::vector<models::AccountInfo> infos);
  void AddAccount(const models::AccountInfo& info);
  void OnMessagesArrived(const QString& account_id,
                         const QList<NewMessage>& messages);
  void ShowNotifications();
  void Notify(const QString& account_id, const QString& message_id,
              const QString& summary, const QString& body);
  void OpenMessage(const QString& account_id, const QString& message_id,
                   const QString& activation_token);
  // Quits when mail is not received in the background, the mail window is
  // closed, and no message is being sent.
  void QuitIfUnneeded();

  std::map<QString, std::unique_ptr<AccountSync>> accounts_;
  // What each account was set up with, to tell when it changes.
  QHash<QString, QString> fingerprints_;
  // Tells the window of changes at most this often, by account.
  QHash<QString, QTimer*> change_timers_;

  bool reloading_ = false;
  bool reload_again_ = false;
  // ReloadAccounts calls answered when the load running is done, and those
  // that came during it, answered after the load that follows.
  QList<QDBusMessage> reload_replies_;
  QList<QDBusMessage> next_replies_;
  utils::KeyringUnlocker keyring_unlocker_;
  QTimer online_accounts_timer_;

  // New messages not told of yet, by account; told of together.
  QHash<QString, QList<NewMessage>> arrived_;
  QTimer notify_timer_;
  // The notifications shown: their account and message.
  QHash<uint, QPair<QString, QString>> notifications_;
  QHash<uint, QString> activation_tokens_;

  QDBusServiceWatcher app_watcher_;
  QTimer quit_timer_;
};

}  // namespace daemon
}  // namespace mail
}  // namespace gxde

#endif  // SRC_MAIL_DAEMON_SYNC_DAEMON_SYNC_DAEMON_H_
