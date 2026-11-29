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

#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <memory>
#include <vector>

#include "src/models/account_configuration/account_info.h"
#include "src/utils/mailsync_handler/goa_token_server/goa_token_server.h"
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
  Q_PROPERTY(int accountIndex READ accountIndex WRITE setAccountIndex NOTIFY
                 accountIndexChanged)
  Q_PROPERTY(int labelIndex READ labelIndex WRITE setLabelIndex NOTIFY
                 labelIndexChanged)
  Q_PROPERTY(int messageIndex READ messageIndex WRITE setMessageIndex NOTIFY
                 messageIndexChanged)
  Q_PROPERTY(QString subject READ subject NOTIFY selectedMessageChanged)
  Q_PROPERTY(QString sender READ sender NOTIFY selectedMessageChanged)
  Q_PROPERTY(QString dateText READ dateText NOTIFY selectedMessageChanged)
  Q_PROPERTY(QString body READ body NOTIFY selectedMessageChanged)
  Q_PROPERTY(QString bodyHtml READ bodyHtml NOTIFY selectedMessageChanged)
  Q_PROPERTY(
      bool bodyIsPlaintext READ bodyIsPlaintext NOTIFY selectedMessageChanged)
  Q_PROPERTY(QString status READ status NOTIFY statusChanged)
  Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

 public:
  explicit MailController(QObject* parent = nullptr);

  QVariantList accounts() const;
  QVariantList labels() const;
  QVariantList messages() const;
  bool hasMoreMessages() const;
  int accountIndex() const;
  int labelIndex() const;
  int messageIndex() const;
  QString subject() const;
  QString sender() const;
  QString dateText() const;
  QString body() const;
  QString bodyHtml() const;
  bool bodyIsPlaintext() const;
  QString status() const;
  bool busy() const;

  void setAccountIndex(int index);
  void setLabelIndex(int index);
  void setMessageIndex(int index);

  /**
   * @brief Fetches GOA accounts, syncs MailSync, and reloads the QML data.
   */
  Q_INVOKABLE void refresh();

  /**
   * @brief Reloads accounts and labels from the MailSync cache without syncing.
   */
  Q_INVOKABLE void reload();

  /**
   * @brief Appends the next page of messages for the current label.
   */
  Q_INVOKABLE void loadMoreMessages();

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

 private:
  struct AccountEntry {
    models::AccountInfo info;
    std::vector<utils::MailsyncLabel> labels;
    QString sync_error;
  };

  void LoadAccounts(bool sync);
  void RebuildLabels();
  void RebuildMessages();
  void LoadSelectedBody();
  void SetStatus(const QString& status);
  void SetBusy(bool busy);

  QVariantMap AccountToVariant(const models::AccountInfo& info) const;
  QVariantMap LabelToVariant(const utils::MailsyncLabel& label) const;
  QVariantMap MessageToVariant(const utils::MailsyncMessage& message) const;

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
  std::unique_ptr<utils::GoaTokenServer> token_server_;
};

}  // namespace controllers
}  // namespace mail
}  // namespace gxde

#endif  // SRC_CONTROLLERS_MAIL_CONTROLLER_H_
