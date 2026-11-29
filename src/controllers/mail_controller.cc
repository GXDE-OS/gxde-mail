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

#include "src/controllers/mail_controller.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QFutureWatcher>
#include <QVariantList>
#include <QVariantMap>
#include <QtConcurrent/QtConcurrent>
#include <utility>

#include "src/utils/goa_account_handler/goa_account_handler.h"

namespace gxde {
namespace mail {
namespace controllers {

namespace {

constexpr int kMaxMessagesPerLabel = 50;

struct BodyFetchResult {
  utils::MailsyncBody body;
  QString error;
};

}  // namespace

MailController::MailController(QObject* parent) : QObject(parent) {}

QVariantList MailController::accounts() const { return accounts_; }

QVariantList MailController::labels() const { return labels_; }

QVariantList MailController::messages() const { return messages_; }

bool MailController::hasMoreMessages() const {
  if (account_index_ < 0 ||
      account_index_ >= static_cast<int>(account_entries_.size()) ||
      label_index_ < 0 ||
      label_index_ >=
          static_cast<int>(account_entries_[account_index_].labels.size())) {
    return false;
  }
  const utils::MailsyncLabel& label =
      account_entries_[account_index_].labels[label_index_];
  return messages_.size() < label.total_messages;
}

int MailController::accountIndex() const { return account_index_; }

int MailController::labelIndex() const { return label_index_; }

int MailController::messageIndex() const { return message_index_; }

QString MailController::subject() const {
  if (!body_.subject.isEmpty()) {
    return body_.subject;
  }
  if (message_index_ >= 0 && message_index_ < messages_.size()) {
    return messages_[message_index_]
        .toMap()
        .value(QStringLiteral("subject"))
        .toString();
  }
  return {};
}

QString MailController::sender() const {
  if (!body_.from.isEmpty()) {
    return body_.from;
  }
  if (message_index_ >= 0 && message_index_ < messages_.size()) {
    return messages_[message_index_]
        .toMap()
        .value(QStringLiteral("from"))
        .toString();
  }
  return {};
}

QString MailController::dateText() const {
  if (message_index_ >= 0 && message_index_ < messages_.size()) {
    return messages_[message_index_]
        .toMap()
        .value(QStringLiteral("dateText"))
        .toString();
  }
  return {};
}

QString MailController::body() const { return body_.body; }

QString MailController::bodyHtml() const {
  if (body_.body.isEmpty()) {
    return {};
  }
  if (body_.is_plaintext) {
    const QString prefix = QStringLiteral(
        "<html><head>"
        "<meta name=\"viewport\" content=\"width=device-width, "
        "initial-scale=1\">"
        "<style>"
        "body{margin:16px;background:#ffffff;color:#1a1a1a;}"
        "pre{white-space:pre-wrap;word-wrap:break-word;"
        "font-family:sans-serif;font-size:14px;}"
        "img{max-width:100%;height:auto;}"
        "</style></head><body><pre>");
    return prefix + body_.body.toHtmlEscaped() +
           QStringLiteral("</pre></body></html>");
  }
  return body_.body;
}

bool MailController::bodyIsPlaintext() const { return body_.is_plaintext; }

QString MailController::status() const { return status_; }

bool MailController::busy() const { return busy_; }

void MailController::setAccountIndex(int index) {
  if (body_fetch_in_progress_) {
    return;
  }
  if (index < 0 || index >= static_cast<int>(account_entries_.size()) ||
      index == account_index_) {
    return;
  }
  account_index_ = index;
  emit accountIndexChanged();
  RebuildLabels();
}

void MailController::setLabelIndex(int index) {
  if (body_fetch_in_progress_) {
    return;
  }
  if (index < 0 || index >= labels_.size() || index == label_index_) {
    return;
  }
  label_index_ = index;
  emit labelIndexChanged();
  RebuildMessages();
}

void MailController::setMessageIndex(int index) {
  if (body_fetch_in_progress_) {
    return;
  }
  if (index < 0 || index >= messages_.size() || index == message_index_) {
    return;
  }
  message_index_ = index;
  emit messageIndexChanged();
  LoadSelectedBody();
}

void MailController::refresh() {
  if (body_fetch_in_progress_) {
    return;
  }
  LoadAccounts(true);
}

void MailController::reload() {
  if (body_fetch_in_progress_) {
    return;
  }
  LoadAccounts(false);
}

void MailController::loadMoreMessages() {
  if (loading_more_ || !hasMoreMessages()) {
    return;
  }
  loading_more_ = true;

  const models::AccountInfo info = account_entries_[account_index_].info;
  utils::MailsyncLabel& label =
      account_entries_[account_index_].labels[label_index_];
  const int offset = static_cast<int>(messages_.size());

  utils::MailsyncHandler handler;
  QString error;
  const std::vector<utils::MailsyncMessage> page =
      handler.FetchMessagesForLabel(info, label, offset, 50, &error);
  if (!error.isEmpty()) {
    SetStatus(QStringLiteral("Could not load more: %1").arg(error));
    loading_more_ = false;
    return;
  }

  qDebug().noquote() << QStringLiteral(
                            "Loaded %1 more messages at offset %2 (total %3)")
                            .arg(page.size())
                            .arg(offset)
                            .arg(label.total_messages);

  for (const utils::MailsyncMessage& message : page) {
    messages_.push_back(MessageToVariant(message));
    label.messages.push_back(message);
  }
  if (page.empty()) {
    label.total_messages = static_cast<int>(messages_.size());
  }

  loading_more_ = false;
  emit messagesChanged();
}

QVariantMap MailController::AccountToVariant(
    const models::AccountInfo& info) const {
  QVariantMap result;
  result.insert(QStringLiteral("id"), info.id);
  result.insert(QStringLiteral("email"), info.email);
  result.insert(QStringLiteral("name"), info.full_name);
  result.insert(QStringLiteral("authType"),
                info.imap_auth_type == models::AuthType::kOauth2Auth
                    ? QStringLiteral("OAuth2")
                    : QStringLiteral("password"));
  return result;
}

QVariantMap MailController::LabelToVariant(
    const utils::MailsyncLabel& label) const {
  QVariantMap result;
  result.insert(QStringLiteral("id"), label.id);
  result.insert(QStringLiteral("path"), label.path);
  result.insert(QStringLiteral("role"), label.role);
  result.insert(QStringLiteral("count"), label.total_messages);
  return result;
}

QVariantMap MailController::MessageToVariant(
    const utils::MailsyncMessage& message) const {
  QVariantMap result;
  result.insert(QStringLiteral("id"), message.id);
  result.insert(QStringLiteral("from"), message.from);
  result.insert(QStringLiteral("subject"), message.subject);
  result.insert(QStringLiteral("date"), message.date);
  result.insert(
      QStringLiteral("dateText"),
      QDateTime::fromSecsSinceEpoch(message.date).toString(Qt::ISODate));
  return result;
}

void MailController::LoadAccounts(bool sync) {
  SetBusy(true);
  SetStatus(QStringLiteral("Fetching GOA accounts..."));
  QCoreApplication::processEvents();

  account_entries_.clear();
  accounts_.clear();
  labels_.clear();
  messages_.clear();
  account_index_ = -1;
  label_index_ = -1;
  message_index_ = -1;
  body_ = {};

  utils::GoaAccountHandler goa_handler;
  const std::vector<models::AccountInfo> infos = goa_handler.FetchGOAAccounts();

  const QString mailsync_binary = utils::MailsyncHandler::FindMailsyncBinary();
  utils::MailsyncHandler mailsync_handler;

  for (const models::AccountInfo& info : infos) {
    AccountEntry entry;
    entry.info = info;

    const bool oauth2 = info.imap_auth_type == models::AuthType::kOauth2Auth;
    const bool can_sync =
        !mailsync_binary.isEmpty() &&
        (oauth2 ? !info.account_path.isEmpty() : !info.password.isEmpty());
    if (sync && can_sync) {
      SetStatus(QStringLiteral("Syncing %1...").arg(info.email));
      QCoreApplication::processEvents();
      QString sync_error;
      mailsync_handler.FetchReceivedMessages(info, &sync_error);
      if (!sync_error.isEmpty()) {
        entry.sync_error = sync_error;
      }
    } else if (sync) {
      entry.sync_error = mailsync_binary.isEmpty()
                             ? QStringLiteral("mailsync binary not found")
                             : QStringLiteral("credentials unavailable");
    }

    QString labels_error;
    entry.labels = mailsync_handler.FetchLabelsWithMessages(
        info, kMaxMessagesPerLabel, &labels_error);
    if (!labels_error.isEmpty() && entry.sync_error.isEmpty()) {
      entry.sync_error = labels_error;
    }

    QVariantMap account = AccountToVariant(info);
    account.insert(QStringLiteral("error"), entry.sync_error);
    accounts_.push_back(account);
    account_entries_.push_back(std::move(entry));
  }

  SetStatus(QStringLiteral("Ready"));
  SetBusy(false);
  emit accountsChanged();
  emit labelsChanged();
  emit messagesChanged();
  emit selectedMessageChanged();
  emit accountIndexChanged();
  emit labelIndexChanged();
  emit messageIndexChanged();

  if (!account_entries_.empty()) {
    account_index_ = -1;
    setAccountIndex(0);
  }

  qInfo().noquote() << QStringLiteral(
                           "MailController loaded: %1 account(s), %2 label(s), "
                           "%3 message(s)")
                           .arg(accounts_.size())
                           .arg(labels_.size())
                           .arg(messages_.size());
}

void MailController::RebuildLabels() {
  labels_.clear();
  label_index_ = -1;
  messages_.clear();
  message_index_ = -1;
  body_ = {};

  if (account_index_ >= 0 &&
      account_index_ < static_cast<int>(account_entries_.size())) {
    for (const utils::MailsyncLabel& label :
         account_entries_[account_index_].labels) {
      labels_.push_back(LabelToVariant(label));
    }
  }

  emit labelsChanged();
  emit messagesChanged();
  emit selectedMessageChanged();
  emit labelIndexChanged();
  emit messageIndexChanged();

  if (!labels_.isEmpty()) {
    int initial_label = 0;
    for (int i = 0; i < labels_.size(); ++i) {
      if (labels_[i].toMap().value(QStringLiteral("role")).toString() ==
          QStringLiteral("inbox")) {
        initial_label = i;
        break;
      }
    }
    setLabelIndex(initial_label);
  }
}

void MailController::RebuildMessages() {
  messages_.clear();
  message_index_ = -1;
  body_ = {};

  if (account_index_ >= 0 &&
      account_index_ < static_cast<int>(account_entries_.size()) &&
      label_index_ >= 0 &&
      label_index_ <
          static_cast<int>(account_entries_[account_index_].labels.size())) {
    const utils::MailsyncLabel& label =
        account_entries_[account_index_].labels[label_index_];
    for (const utils::MailsyncMessage& message : label.messages) {
      messages_.push_back(MessageToVariant(message));
    }
  }

  emit messagesChanged();
  emit selectedMessageChanged();
  emit messageIndexChanged();

  if (!messages_.isEmpty()) {
    setMessageIndex(0);
  }
}

void MailController::LoadSelectedBody() {
  body_ = {};
  if (account_index_ < 0 ||
      account_index_ >= static_cast<int>(account_entries_.size()) ||
      message_index_ < 0 || message_index_ >= messages_.size()) {
    emit selectedMessageChanged();
    return;
  }

  const QVariantMap message = messages_[message_index_].toMap();
  const QString message_id = message.value(QStringLiteral("id")).toString();
  const models::AccountInfo info = account_entries_[account_index_].info;

  utils::MailsyncHandler mailsync_handler;
  QString error;
  body_ = mailsync_handler.FetchMessageBody(info, message_id, &error);
  if (error.isEmpty() && !body_.body.isEmpty()) {
    qDebug().noquote() << QStringLiteral(
                              "Selected message %1, cached body length %2")
                              .arg(message_id)
                              .arg(body_.body.size());
    emit selectedMessageChanged();
    return;
  }

  body_.message_id = message_id;
  body_.subject = message.value(QStringLiteral("subject")).toString();
  body_.from = message.value(QStringLiteral("from")).toString();
  body_.body = QStringLiteral("Fetching message body...");
  body_.is_plaintext = true;
  emit selectedMessageChanged();

  body_fetch_in_progress_ = true;
  SetStatus(QStringLiteral("Fetching message body..."));

  QString token_url;
  if (info.imap_auth_type == models::AuthType::kOauth2Auth) {
    if (info.account_path.isEmpty()) {
      body_fetch_in_progress_ = false;
      SetStatus(QStringLiteral("Ready"));
      body_.body =
          QStringLiteral("GOA account has no D-Bus path for token refresh");
      emit selectedMessageChanged();
      return;
    }

    utils::GoaAccountHandler goa_handler;
    const QString account_path = info.account_path;
    token_server_ = std::make_unique<utils::GoaTokenServer>(
        [goa_handler, account_path](int* expires_in) {
          return goa_handler.FetchOAuth2AccessToken(account_path, expires_in);
        });
    QString server_error;
    if (!token_server_->Start(&server_error)) {
      token_server_.reset();
      body_fetch_in_progress_ = false;
      SetStatus(QStringLiteral("Ready"));
      body_.body = QStringLiteral("could not start the GOA token endpoint: %1")
                       .arg(server_error);
      emit selectedMessageChanged();
      return;
    }
    token_url = token_server_->url();
  }

  auto* watcher = new QFutureWatcher<BodyFetchResult>(this);
  connect(watcher, &QFutureWatcher<BodyFetchResult>::finished, this,
          [this, watcher]() {
            const BodyFetchResult result = watcher->result();
            watcher->deleteLater();
            token_server_.reset();
            body_fetch_in_progress_ = false;
            SetStatus(QStringLiteral("Ready"));

            if (!result.error.isEmpty() || result.body.body.isEmpty()) {
              body_.body =
                  result.error.isEmpty()
                      ? QStringLiteral("message body is not cached yet")
                      : result.error;
              body_.is_plaintext = true;
            } else {
              body_ = result.body;
            }

            qDebug().noquote()
                << QStringLiteral("Fetched body length %1, error: %2")
                       .arg(body_.body.size())
                       .arg(result.error);
            emit selectedMessageChanged();
          });

  watcher->setFuture(QtConcurrent::run([info, message_id, token_url]() {
    BodyFetchResult result;
    utils::MailsyncHandler handler;
    result.body = handler.FetchMessageBodyBlocking(info, message_id, token_url,
                                                   30000, &result.error);
    return result;
  }));
}

void MailController::SetStatus(const QString& status) {
  if (status_ == status) {
    return;
  }
  status_ = status;
  emit statusChanged();
}

void MailController::SetBusy(bool busy) {
  if (busy_ == busy) {
    return;
  }
  busy_ = busy;
  emit busyChanged();
}

}  // namespace controllers
}  // namespace mail
}  // namespace gxde
