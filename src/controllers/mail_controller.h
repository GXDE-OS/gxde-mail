/* Copyright (C) 2026 CharOfString <root@charofstring.cc>
 *
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, version 3.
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

#include <QFuture>
#include <QObject>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <vector>

#include "src/models/account_configuration/account_info.h"
#include "src/utils/mailsync_handler/goa_token_server/goa_token_server.h"
#include "src/utils/keyring_unlocker/keyring_unlocker.h"
#include "src/utils/mailsync_handler/mailsync_handler.h"

namespace gxde {
namespace mail {
namespace controllers {

class MailController : public QObject {
  Q_OBJECT

  Q_PROPERTY(QVariantList accounts READ accounts NOTIFY accountsChanged)
  Q_PROPERTY(QVariantList labels READ labels NOTIFY labelsChanged)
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
  Q_PROPERTY(QString dateText READ dateText NOTIFY selectedMessageChanged)
  // Seconds since the epoch; 0 when nothing is selected.
  Q_PROPERTY(qint64 date READ date NOTIFY selectedMessageChanged)
  Q_PROPERTY(QString body READ body NOTIFY selectedMessageChanged)
  Q_PROPERTY(QString bodyHtml READ bodyHtml NOTIFY selectedMessageChanged)
  Q_PROPERTY(
      bool bodyIsPlaintext READ bodyIsPlaintext NOTIFY selectedMessageChanged)
  Q_PROPERTY(QString status READ status NOTIFY statusChanged)
  Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
  // Messages are being sent, or wait to be.
  Q_PROPERTY(bool sending READ sending NOTIFY sendingChanged)

 public:
  explicit MailController(QObject* parent = nullptr);
  ~MailController() override;

  QVariantList accounts() const;
  QVariantList labels() const;
  QVariantList messages() const;
  bool hasMoreMessages() const;
  int messageCount() const;
  int messagesGeneration() const;
  int accountIndex() const;
  int labelIndex() const;
  int messageIndex() const;
  QString subject() const;
  QString sender() const;
  QString dateText() const;
  qint64 date() const;
  QString body() const;
  QString bodyHtml() const;
  bool bodyIsPlaintext() const;
  QString status() const;
  bool busy() const;
  bool sending() const;

  void setAccountIndex(int index);
  void setLabelIndex(int index);
  void setMessageIndex(int index);

  /**
   * @brief Fetches GOA accounts, syncs MailSync, and reloads the QML data.
   *
   * Runs in the background; the selection is kept when the data comes back.
   * Asked for while another load runs, it starts once that one is done.
   */
  Q_INVOKABLE void refresh();

  /**
   * @brief Reloads accounts and labels from the MailSync cache without syncing.
   *
   * Runs in the background, like refresh().
   */
  Q_INVOKABLE void reload();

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
   * @brief Queues a message to send from an account.
   *
   * @p message holds to, cc and bcc (lists of maps with name and email),
   * subject, html and attachments (local paths).  Messages go out one at a
   * time, once no sync runs; sendFinished() tells how it went.
   *
   * @return An ID for sendFinished(), or an empty string when the account
   *         does not exist.
   */
  Q_INVOKABLE QString send(int account_index, const QVariantMap& message);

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
  void sendingChanged();
  // @p error is empty when the message was sent.
  void sendFinished(const QString& id, bool sent, const QString& error);

 private:
  struct AccountEntry {
    models::AccountInfo info;
    std::vector<utils::MailsyncLabel> labels;
    QString sync_error;
  };

  /**
   * @brief Starts loading the accounts on a worker thread.
   * @param sync Whether MailSync syncs each account with its server first.
   */
  void StartLoad(bool sync);
  // The rest of StartLoad(), once the keyring is unlocked.
  void RunLoad(bool sync);

  /**
   * @brief Fetches the GOA accounts and reads their labels; runs on a worker
   *        thread.
   */
  static std::vector<AccountEntry> LoadEntries(
      bool sync, std::shared_ptr<std::atomic_bool> cancel,
      const std::function<void(const QString&)>& report);

  /**
   * @brief Shows freshly loaded accounts, keeping the selected account, label
   *        and message where they still exist.
   */
  void ApplyEntries(std::vector<AccountEntry> entries);
  void RebuildLabels();
  void RebuildMessages();
  void LoadSelectedBody();
  // The rest of LoadSelectedBody() when the body is not cached.
  void FetchBodyFromServer(const models::AccountInfo& info,
                           const QString& message_id);
  // Sends the next queued message, unless MailSync is busy with this data.
  void StartNextSend();
  void FinishSend(const QString& id, bool sent, const QString& error);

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
  QVariantMap LabelToVariant(const utils::MailsyncLabel& label) const;
  QVariantMap MessageToVariant(const utils::MailsyncMessage& message) const;

  struct SendResult {
    bool sent = false;
    QString error;
  };

  struct PendingSend {
    QString id;
    models::AccountInfo info;
    utils::MailsyncOutgoing message;
  };

  // The rest of StartNextSend(), once the keyring is unlocked.
  void RunSend(PendingSend next);

  std::vector<AccountEntry> account_entries_;
  QVariantList accounts_;
  QVariantList labels_;
  QVariantList messages_;
  int account_index_ = -1;
  int label_index_ = -1;
  int message_index_ = -1;
  utils::MailsyncBody body_;
  QString status_;
  bool busy_ = false;
  bool body_fetch_in_progress_ = false;
  bool loading_more_ = false;
  int messages_generation_ = 0;
  // A load (and maybe a sync) runs on a worker thread.
  bool load_in_progress_ = false;
  bool syncing_ = false;
  // refresh() was asked for while a load ran.
  bool pending_sync_ = false;
  // The selected body is not cached; it is fetched once the sync is done, so
  // two MailSync processes never work on one database.
  bool body_fetch_pending_ = false;
  // Tells the worker to stop waiting for MailSync, e.g. when quitting.
  std::shared_ptr<std::atomic_bool> cancel_ =
      std::make_shared<std::atomic_bool>(false);
  QFuture<std::vector<AccountEntry>> load_future_;
  // Messages to send, and whether one is being sent; MailSync works on one
  // thing at a time so that no two processes share an account's database.
  std::deque<PendingSend> send_queue_;
  bool sending_ = false;
  QFuture<SendResult> send_future_;
  utils::KeyringUnlocker keyring_unlocker_;
  std::unique_ptr<utils::GoaTokenServer> token_server_;
};

}  // namespace controllers
}  // namespace mail
}  // namespace gxde

#endif  // SRC_CONTROLLERS_MAIL_CONTROLLER_H_
