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
 * Exposes GOA accounts, labels, messages, and bodies to QML.
 */

#ifndef SRC_CONTROLLERS_MAIL_CONTROLLER_H_
#define SRC_CONTROLLERS_MAIL_CONTROLLER_H_

#include <QDBusMessage>
#include <QFuture>
#include <QObject>
#include <QPair>
#include <QHash>
#include <QJsonObject>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

#include "src/models/account_configuration/account_info.h"
#include "src/utils/account_profile_store/account_profile_store.h"
#include "src/utils/daemon_client/daemon_client.h"
#include "src/utils/keyring_unlocker/keyring_unlocker.h"
#include "src/utils/mailsync_handler/mailsync_handler.h"

namespace gxde {
namespace mail {
namespace controllers {

class MailReaderSchemeHandler;

class MailController : public QObject {
  Q_OBJECT
  // What the sync daemon calls on the session bus.
  Q_CLASSINFO("D-Bus Interface", "org.gxde.Mail")

  Q_PROPERTY(QVariantList accounts READ accounts NOTIFY accountsChanged)
  Q_PROPERTY(QVariantList labels READ labels NOTIFY labelsChanged)
  // The account has Gmail's labels, which a message may have several of;
  // otherwise its folders, which a message is in one of.
  Q_PROPERTY(bool usesLabels READ usesLabels NOTIFY labelsChanged)
  Q_PROPERTY(QVariantList messages READ messages NOTIFY messagesChanged)
  Q_PROPERTY(bool hasMoreMessages READ hasMoreMessages NOTIFY messagesChanged)
  Q_PROPERTY(int messageCount READ messageCount NOTIFY messagesChanged)
  // Changes whenever the message list is replaced rather than appended to.
  Q_PROPERTY(int messagesGeneration READ messagesGeneration NOTIFY
                 messagesChanged)
  Q_PROPERTY(int accountIndex READ accountIndex WRITE setAccountIndex NOTIFY
                 accountIndexChanged)
  Q_PROPERTY(int labelIndex READ labelIndex WRITE setLabelIndex NOTIFY
                 labelIndexChanged)
  Q_PROPERTY(int messageIndex READ messageIndex WRITE setMessageIndex NOTIFY
                 messageIndexChanged)
  Q_PROPERTY(QString subject READ subject NOTIFY selectedMessageChanged)
  Q_PROPERTY(QString sender READ sender NOTIFY selectedMessageChanged)
  Q_PROPERTY(QString to READ to NOTIFY selectedMessageChanged)
  Q_PROPERTY(QString cc READ cc NOTIFY selectedMessageChanged)
  Q_PROPERTY(QString bcc READ bcc NOTIFY selectedMessageChanged)
  Q_PROPERTY(QString dateText READ dateText NOTIFY selectedMessageChanged)
  // Seconds since the epoch; 0 when nothing is selected.
  Q_PROPERTY(qint64 date READ date NOTIFY selectedMessageChanged)
  Q_PROPERTY(QString body READ body NOTIFY selectedMessageChanged)
  Q_PROPERTY(QUrl bodyUrl READ bodyUrl NOTIFY selectedMessageChanged)
  // The body of the message shown is being downloaded.
  Q_PROPERTY(bool bodyFetching READ bodyFetching NOTIFY selectedMessageChanged)
  // The message shown can be replied to or forwarded; see respond().
  Q_PROPERTY(bool canRespond READ canRespond NOTIFY selectedMessageChanged)
  Q_PROPERTY(
      bool bodyIsPlaintext READ bodyIsPlaintext NOTIFY selectedMessageChanged)
  Q_PROPERTY(
      QVariantList attachments READ attachments NOTIFY selectedMessageChanged)
  Q_PROPERTY(QString status READ status NOTIFY statusChanged)
  Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
  // The accounts are known: the first load is done.
  Q_PROPERTY(bool loaded READ loaded NOTIFY loadedChanged)
  // Messages are being sent, or wait to be.
  Q_PROPERTY(bool sending READ sending NOTIFY sendingChanged)
  // GNOME Online Accounts' own window, gnome-online-accounts-gtk, is there.
  Q_PROPERTY(bool onlineAccountsAvailable READ onlineAccountsAvailable CONSTANT)
  // The sync daemon receives mail, and tells of new messages, also while the
  // window is closed; see utils::BackgroundSync.
  Q_PROPERTY(bool backgroundSync READ backgroundSync WRITE setBackgroundSync
                 NOTIFY backgroundSyncChanged)

 public:
  explicit MailController(QObject* parent = nullptr);
  ~MailController() override;
  static void RegisterReaderScheme();

  QVariantList accounts() const;
  QVariantList labels() const;
  bool usesLabels() const;
  QVariantList messages() const;
  bool hasMoreMessages() const;
  int messageCount() const;
  int messagesGeneration() const;
  int accountIndex() const;
  int labelIndex() const;
  int messageIndex() const;
  QString subject() const;
  QString sender() const;
  QString to() const;
  QString cc() const;
  QString bcc() const;
  QString dateText() const;
  qint64 date() const;
  QString body() const;
  QUrl bodyUrl() const;
  bool bodyFetching() const;
  bool canRespond() const;
  bool bodyIsPlaintext() const;
  QVariantList attachments() const;
  QString status() const;
  bool busy() const;
  bool loaded() const;
  bool sending() const;

  bool backgroundSync() const;
  void setAccountIndex(int index);
  void setLabelIndex(int index);
  void setMessageIndex(int index);
  void setBackgroundSync(bool enabled);

  /**
   * @brief Takes the window's name on the session bus, by which the sync
   *        daemon opens the messages it told of, and which keeps GXDE Mail to
   *        one window.
   *
   * @return false when another window has it: this one is to hand it what
   *         it was started for, and end.  True without a session bus.
   */
  bool Claim();

  /**
   * @brief Starts the sync daemon.
   */
  void Connect();

  /**
   * @brief Has the sync daemon sync every account now; the mail reloads as
   *        it comes in.
   */
  Q_INVOKABLE void refresh();

  /**
   * @brief Reloads accounts and labels from the MailSync cache.
   *
   * Runs in the background; the selection is kept when the data comes back.
   * Asked for while another load runs, it starts once that one is done.
   */
  Q_INVOKABLE void reload();

  /**
   * @brief Shows a message, e.g. one a notification told of: selects its
   *        account and inbox, and it, once they are loaded.  An empty
   *        @p message_id shows the newest.
   */
  Q_INVOKABLE void openMessage(const QString& account_id,
                               const QString& message_id);

  /**
   * @brief Opens a new message filled from the mailto: link @p link, which
   *        GXDE Mail was asked to open as the default mail program.
   */
  Q_INVOKABLE void compose(const QString& link);

  /**
   * @brief Creates a label, or a folder, on the server; a "/" in @p name
   *        nests it.
   * @return Why it cannot be, or empty when it is queued: changeFailed()
   *         tells if the server refused it.
   */
  Q_INVOKABLE QString createFolder(const QString& name);
  /**
   * @brief Renames the label or folder at @p label_index (of labels) to the
   *        full name @p name.  See createFolder().
   */
  Q_INVOKABLE QString renameFolder(int label_index, const QString& name);
  /**
   * @brief Deletes the label or folder at @p label_index from the server: a
   *        folder with its messages and the folders in it; a label from the
   *        messages, which stay.  See createFolder().
   */
  Q_INVOKABLE QString deleteFolder(int label_index);
  /**
   * @brief Puts the label at @p label_index on the message, or takes it off.
   */
  Q_INVOKABLE void setMessageLabel(const QString& message_id, int label_index,
                                   bool on);
  /**
   * @brief Moves the message to the folder at @p label_index.
   */
  Q_INVOKABLE void moveMessage(const QString& message_id, int label_index);

  /**
   * @brief Appends the next page of messages for the current label.
   *
   * Reads the page on a worker thread; does nothing while a page is loading.
   */
  Q_INVOKABLE void loadMoreMessages();

  /**
   * @brief Returns the messages from @p start on.
   *
   * Lets QML convert only the messages it has not seen, instead of the whole
   * list that the messages property hands over.
   */
  Q_INVOKABLE QVariantList messageSlice(int start) const;

  /**
   * @brief Returns the contacts of an account, for completing addresses.
   *
   * Each is a map with name, email and refs (how often it was used), the most
   * used first.
   */
  Q_INVOKABLE QVariantList contacts(int account_index) const;

  /**
   * @brief Describes a local file to attach: its path, name, size, a
   *        readable size and a theme icon name.
   *
   * The map is empty when @p url is not an existing local file.
   */
  Q_INVOKABLE QVariantMap attachmentInfo(const QUrl& url) const;

  /**
   * @brief Opens a cached attachment of the selected message with the system's
   *        default application.
   */
  Q_INVOKABLE bool openAttachment(const QString& path);

  /**
   * @brief Saves a cached attachment of the selected message to @p destination.
   * @return Empty string on success, or an error message.
   */
  Q_INVOKABLE QString saveAttachment(const QString& path,
                                     const QUrl& destination) const;
  Q_INVOKABLE QUrl suggestedSaveUrl(const QString& filename) const;

  /**
   * @brief Starts the answer to the message shown.
   *
   * @param kind "reply", "replyAll" or "forward".
   * @return What utils::BuildResponse() gives, with attachments as file URLs,
   *         accountIndex, and quoteUrl, the page that shows the message
   *         quoted until releaseQuote().  Empty when it cannot be answered.
   */
  Q_INVOKABLE QVariantMap respond(const QString& kind);
  Q_INVOKABLE void releaseQuote(const QUrl& url);

  /**
   * @brief Queues a message to send from an account.
   *
   * @p message holds to, cc and bcc (lists of maps with name and email),
   * subject, html and attachments (local paths); one that answers another
   * also quoteHtml, inlineImages, and replyToMessageId or
   * forwardedMessageId, as respond() gives them.  The sync daemon sends it,
   * also when the window is closed meanwhile; sendFinished() tells how it
   * went.
   *
   * @return An ID for sendFinished(), or an empty string when the account
   *         does not exist.
   */
  Q_INVOKABLE QString send(int account_index, const QVariantMap& message);

  /**
   * @brief Looks up the servers for an address; serversGuessed() gives them.
   */
  Q_INVOKABLE void guessServers(const QString& email);

  /**
   * @brief The settings of an account added in GXDE Mail, for editing: as
   *        saveAccount() takes them, without the passwords.  Empty for other
   *        accounts.
   */
  Q_INVOKABLE QVariantMap accountSettings(const QString& id) const;

  /**
   * @brief Checks an account's settings by signing in to its servers, then
   *        saves it; accountSaveFinished() tells how it went.
   *
   * @p settings holds id (empty for a new account), name, email, imapHost,
   * imapPort, imapSecurity, imapUser, imapPassword, smtpHost, smtpPort,
   * smtpSecurity, smtpUser, smtpPassword, smtpSamePassword and
   * allowInsecure.  An empty password of an existing account keeps the one
   * it has.
   *
   * @return An ID for accountSaveFinished().
   */
  Q_INVOKABLE QString saveAccount(const QVariantMap& settings);

  /**
   * @brief Cancels an in-flight saveAccount() check.
   */
  Q_INVOKABLE void cancelSaveAccount(const QString& request_id);

  /**
   * @brief Removes an account added in GXDE Mail, with its passwords and the
   *        mail kept for it.
   * @return An error, or an empty string.
   */
  Q_INVOKABLE QString removeAccount(const QString& id);

  /**
   * @brief Sets the name an account is shown by in GXDE Mail, which nobody
   *        else sees; empty for its own.
   * @return An error, or an empty string.
   */
  Q_INVOKABLE QString setAccountDisplayName(const QString& id,
                                            const QString& name);

  /**
   * @brief Sets an account's picture in GXDE Mail from the image @p file;
   *        an empty URL takes it away, for the letter.
   * @return An error, or an empty string.
   */
  Q_INVOKABLE QString setAccountAvatar(const QString& id, const QUrl& file);

  bool onlineAccountsAvailable() const;

  /**
   * @brief Opens gnome-online-accounts-gtk, to add or change accounts there;
   *        the accounts reload when it changes them.
   * @return Whether it started.
   */
  Q_INVOKABLE bool openOnlineAccounts();

 signals:
  void accountsChanged();
  void labelsChanged();
  void messagesChanged();
  void accountIndexChanged();
  void labelIndexChanged();
  void messageIndexChanged();
  void selectedMessageChanged();
  void statusChanged();
  void busyChanged();
  void loadedChanged();
  void sendingChanged();
  // @p error is empty when the message was sent.
  void sendFinished(const QString& id, bool sent, const QString& error);
  // A change to the labels, folders or messages failed on the server.
  void changeFailed(const QString& title, const QString& error);
  // @p servers as accountSettings() has them, with hint ("none",
  // "appPassword" or "onlineAccounts") and known (false for a guess).
  void serversGuessed(const QString& email, const QVariantMap& servers);
  // @p service is "imap" or "smtp" when that server refused the settings;
  // @p accountId is the account's, new or not.
  void accountSaveFinished(const QString& id, bool saved, const QString& error,
                           const QString& service, const QString& accountId);
  void accountSaveStatus(const QString& id, const QString& status);
  // GNOME Online Accounts got an account with mail; it shows after the
  // reload that follows.
  void onlineAccountAdded(const QString& accountId);
  void backgroundSyncChanged();
  // The window should come to the front.
  void activateRequested();
  // A new message is to be written, filled from @p draft: see
  // utils::ParseMailto().
  void composeRequested(const QVariantMap& draft);

 public slots:
  // A notification of the sync daemon was clicked; see openMessage().
  Q_SCRIPTABLE void OpenMessage(const QString& account_id,
                                const QString& message_id,
                                const QString& activation_token);
  // GXDE Mail was started again while this window runs.
  Q_SCRIPTABLE void Activate(const QString& activation_token);
  // A mailto: link was opened with GXDE Mail while this window runs; see
  // compose().
  Q_SCRIPTABLE void Compose(const QString& link,
                            const QString& activation_token);

 private slots:
  // ObjectManager signals of GNOME Online Accounts.
  void OnOnlineAccountsChanged(const QDBusMessage& message);

 private:
  struct AccountEntry {
    models::AccountInfo info;
    std::vector<utils::MailsyncLabel> labels;
    QString sync_error;
    // Its picture when it has none of its own: the user's on this computer.
    QString system_avatar;
  };

  /**
   * @brief Starts loading the accounts and their mail on a worker thread.
   */
  void StartLoad();

  /**
   * @brief Fetches the accounts, reads their labels from the MailSync cache
   *        and asks the daemon what keeps them from syncing; runs on a worker
   *        thread.
   */
  static std::vector<AccountEntry> LoadEntries(
      std::shared_ptr<std::atomic_bool> cancel,
      const std::function<void(const QString&)>& report,
      const QString& active_account_id, const QString& active_label_id,
      int active_limit);

  /**
   * @brief Shows freshly loaded accounts, keeping the selected account, label
   *        and message where they still exist.
   */
  void ApplyEntries(std::vector<AccountEntry> entries);
  void RebuildLabels();
  void RebuildMessages();
  void LoadSelectedBody();
  void NotifySelectedMessageChanged();
  // The rest of LoadSelectedBody() when the body is not cached: the daemon
  // fetches it, and it is read once it is in the cache.
  void FetchBody(const models::AccountInfo& info, const QString& message_id);
  void FinishSend(const QString& id, bool sent, const QString& error);
  // Selects the message openMessage() was asked for, once it is loaded.
  void SelectOpenedMessage();

  /**
   * @brief Runs @p then once the keyring GOA keeps credentials in is
   *        unlocked, showing the system's unlock prompt first when it is
   *        locked.  @p then runs either way; without the keyring the work
   *        reports GOA's error.
   */
  void WithKeyring(std::function<void()> then);
  void SetStatus(const QString& status);
  void SetBusy(bool busy);

  QVariantMap AccountToVariant(const models::AccountInfo& info) const;
  // Saves profiles_, and shows the accounts with it.
  QString SaveProfiles();
  QVariantMap LabelToVariant(const utils::MailsyncLabel& label) const;
  QVariantMap MessageToVariant(const utils::MailsyncMessage& message) const;
  // The current account's label or folder at @p label_index; empty when
  // there is none, or it is not one on the server (Unread).
  QVariantMap ServerLabel(int label_index) const;
  // Queues a MailSync task for the current account with the daemon.
  QString QueueChange(const QJsonObject& task, const QString& failure);

  std::vector<AccountEntry> account_entries_;
  QVariantList accounts_;
  // How the accounts are shown in GXDE Mail.
  utils::AccountProfileStore profiles_;
  // See AccountEntry::system_avatar.
  QString system_avatar_;
  QVariantList labels_;
  QVariantList messages_;
  int account_index_ = -1;
  int label_index_ = -1;
  int message_index_ = -1;
  utils::MailsyncBody body_;
  std::unique_ptr<MailReaderSchemeHandler> reader_;
  QString status_;
  bool busy_ = false;
  bool loaded_ = false;
  bool loading_more_ = false;
  int messages_generation_ = 0;
  // A load runs on a worker thread.
  bool load_in_progress_ = false;
  // A load was asked for while one ran.
  bool pending_load_ = false;
  // Tells the workers to stop, e.g. when quitting.
  std::shared_ptr<std::atomic_bool> cancel_ =
      std::make_shared<std::atomic_bool>(false);
  QFuture<std::vector<AccountEntry>> load_future_;
  // Waits for the selected body to come into the cache; the flag gives up
  // on it when another message is selected.
  QFuture<utils::MailsyncBody> body_future_;
  std::shared_ptr<std::atomic_bool> body_cancel_;
  QHash<QString, std::shared_ptr<std::atomic_bool>> save_cancels_;
  // The messages the daemon is sending, by ID.
  QSet<QString> sends_;
  // What the changes queued with the daemon were, said for when they fail; by
  // request ID.
  QHash<QString, QString> changes_;
  utils::DaemonClient daemon_;
  // The daemon tells of changes account by account; one reload follows.
  QTimer reload_timer_;
  utils::KeyringUnlocker keyring_unlocker_;
  // The account to show after the next load, e.g. one just added.
  QString select_account_id_;
  // The account and message openMessage() was asked for.
  QPair<QString, QString> opened_message_;
  bool opening_message_ = false;
  // Changes in GNOME Online Accounts come in bursts; one reload follows.
  QTimer online_accounts_timer_;
  // The account to select after it.
  QString online_account_added_;
};

}  // namespace controllers
}  // namespace mail
}  // namespace gxde

#endif  // SRC_CONTROLLERS_MAIL_CONTROLLER_H_
