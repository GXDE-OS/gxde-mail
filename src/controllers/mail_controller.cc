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

#include <mutex>

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDnsLookup>
#include <QDateTime>
#include <QDebug>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QLocale>
#include <QMimeDatabase>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QUuid>
#include <QVariantList>
#include <QVariantMap>
#include <QtConcurrent/QtConcurrent>
#include <utility>

#include "src/utils/goa_account_handler/goa_account_handler.h"
#include "src/utils/local_account_store/local_account_store.h"
#include "src/utils/mail_providers/mail_providers.h"

namespace gxde {
namespace mail {
namespace controllers {

namespace {

constexpr int kMaxMessagesPerLabel = 50;
// Contacts offered when typing an address; the most used ones.
constexpr int kMaxContacts = 5000;

struct AccountSaveResult {
  bool saved = false;
  QString error;
  QString service;
};

QVariantMap ProviderToVariant(const utils::MailProvider& provider, bool known) {
  QVariantMap result;
  result.insert(QStringLiteral("imapHost"), provider.imap.host);
  result.insert(QStringLiteral("imapPort"), provider.imap.port);
  result.insert(QStringLiteral("imapSecurity"), provider.imap.security);
  result.insert(QStringLiteral("smtpHost"), provider.smtp.host);
  result.insert(QStringLiteral("smtpPort"), provider.smtp.port);
  result.insert(QStringLiteral("smtpSecurity"), provider.smtp.security);
  switch (provider.hint) {
    case utils::MailProvider::Hint::kAppPassword:
      result.insert(QStringLiteral("hint"), QStringLiteral("appPassword"));
      break;
    case utils::MailProvider::Hint::kOnlineAccounts:
      result.insert(QStringLiteral("hint"), QStringLiteral("onlineAccounts"));
      break;
    default:
      result.insert(QStringLiteral("hint"), QStringLiteral("none"));
  }
  result.insert(QStringLiteral("known"), known);
  return result;
}

struct BodyFetchResult {
  utils::MailsyncBody body;
  QString error;
};

}  // namespace

namespace {

const char kGoaService[] = "org.gnome.OnlineAccounts";
const char kGoaPath[] = "/org/gnome/OnlineAccounts";
const char kGoaMailInterface[] = "org.gnome.OnlineAccounts.Mail";
const char kObjectManager[] = "org.freedesktop.DBus.ObjectManager";

QString OnlineAccountsProgram() {
  return QStandardPaths::findExecutable(
      QStringLiteral("gnome-online-accounts-gtk"));
}

}  // namespace

MailController::MailController(QObject* parent) : QObject(parent) {
  online_accounts_timer_.setSingleShot(true);
  online_accounts_timer_.setInterval(800);
  connect(&online_accounts_timer_, &QTimer::timeout, this, [this]() {
    const bool sync = std::exchange(online_accounts_sync_, false);
    const QString added = std::exchange(online_account_added_, QString());
    if (!added.isEmpty()) {
      select_account_id_ = added;
      emit onlineAccountAdded(added);
    }
    StartLoad(sync);
  });

  // An account added, removed, or with its mail turned on or off.
  QDBusConnection bus = QDBusConnection::sessionBus();
  for (const char* name : {"InterfacesAdded", "InterfacesRemoved"}) {
    bus.connect(QString::fromLatin1(kGoaService), QString::fromLatin1(kGoaPath),
                QString::fromLatin1(kObjectManager), QString::fromLatin1(name),
                this, SLOT(OnOnlineAccountsChanged(QDBusMessage)));
  }
}

void MailController::OnOnlineAccountsChanged(const QDBusMessage& message) {
  const QList<QVariant> arguments = message.arguments();
  if (arguments.size() < 2) {
    return;
  }
  const QString path =
      arguments.at(0).value<QDBusObjectPath>().path();
  if (message.member() == QStringLiteral("InterfacesAdded")) {
    const auto interfaces =
        qdbus_cast<QMap<QString, QVariantMap>>(arguments.at(1));
    if (!interfaces.contains(QString::fromLatin1(kGoaMailInterface))) {
      return;
    }
    // A new account: sync it, and show it.
    online_accounts_sync_ = true;
    online_account_added_ = path.section(u'/', -1);
  } else if (!arguments.at(1).toStringList().contains(
                 QString::fromLatin1(kGoaMailInterface))) {
    return;
  }
  online_accounts_timer_.start();
}

bool MailController::onlineAccountsAvailable() const {
  return !OnlineAccountsProgram().isEmpty();
}

bool MailController::openOnlineAccounts() {
  const QString program = OnlineAccountsProgram();
  return !program.isEmpty() && QProcess::startDetached(program, {});
}

MailController::~MailController() {
  // Do not keep the application waiting for MailSync on quit.
  cancel_->store(true);
  load_future_.waitForFinished();
  send_future_.waitForFinished();
}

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

int MailController::messageCount() const {
  return static_cast<int>(messages_.size());
}

int MailController::messagesGeneration() const { return messages_generation_; }

QVariantList MailController::messageSlice(int start) const {
  if (start <= 0) {
    return messages_;
  }
  if (start >= messages_.size()) {
    return {};
  }
  return messages_.mid(start);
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

qint64 MailController::date() const {
  if (message_index_ >= 0 && message_index_ < messages_.size()) {
    return messages_[message_index_]
        .toMap()
        .value(QStringLiteral("date"))
        .toLongLong();
  }
  return 0;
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
        "</style></head><body><pre dir=\"auto\">");
    return prefix + body_.body.toHtmlEscaped() +
           QStringLiteral("</pre></body></html>");
  }
  return body_.body;
}

bool MailController::bodyIsPlaintext() const { return body_.is_plaintext; }

QString MailController::status() const { return status_; }

bool MailController::busy() const { return busy_; }

bool MailController::sending() const {
  return sending_ || !send_queue_.empty();
}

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
  StartLoad(true);
}

void MailController::reload() {
  if (body_fetch_in_progress_) {
    return;
  }
  StartLoad(false);
}

void MailController::loadMoreMessages() {
  if (loading_more_ || !hasMoreMessages()) {
    return;
  }
  loading_more_ = true;

  const models::AccountInfo info = account_entries_[account_index_].info;
  const utils::MailsyncLabel& current =
      account_entries_[account_index_].labels[label_index_];
  // The worker needs the label's identity, not its messages.
  utils::MailsyncLabel label;
  label.id = current.id;
  label.path = current.path;
  label.role = current.role;
  label.source = current.source;
  label.total_messages = current.total_messages;
  const int offset = static_cast<int>(messages_.size());
  const int generation = messages_generation_;

  struct PageResult {
    std::vector<utils::MailsyncMessage> messages;
    QString error;
  };
  auto* watcher = new QFutureWatcher<PageResult>(this);
  connect(watcher, &QFutureWatcher<PageResult>::finished, this,
          [this, watcher, generation, offset]() {
            const PageResult result = watcher->result();
            watcher->deleteLater();
            loading_more_ = false;

            // The list was replaced, or another page came in, meanwhile.
            if (generation != messages_generation_ ||
                offset != static_cast<int>(messages_.size())) {
              return;
            }
            if (!result.error.isEmpty()) {
              SetStatus(tr("Could not load more: %1")
                            .arg(result.error));
              return;
            }

            utils::MailsyncLabel& label =
                account_entries_[account_index_].labels[label_index_];
            qDebug().noquote()
                << QStringLiteral(
                       "Loaded %1 more messages at offset %2 (total %3)")
                       .arg(result.messages.size())
                       .arg(offset)
                       .arg(label.total_messages);
            for (const utils::MailsyncMessage& message : result.messages) {
              messages_.push_back(MessageToVariant(message));
              label.messages.push_back(message);
            }
            if (result.messages.empty()) {
              label.total_messages = static_cast<int>(messages_.size());
            }
            emit messagesChanged();
          });
  watcher->setFuture(QtConcurrent::run([info, label, offset]() {
    PageResult result;
    utils::MailsyncHandler handler;
    result.messages =
        handler.FetchMessagesForLabel(info, label, offset, 50, &result.error);
    return result;
  }));
}

QVariantMap MailController::AccountToVariant(
    const models::AccountInfo& info) const {
  QVariantMap result;
  result.insert(QStringLiteral("id"), info.id);
  result.insert(QStringLiteral("email"), info.email);
  result.insert(QStringLiteral("name"), info.full_name);
  // Added in GXDE Mail, rather than in GNOME Online Accounts.
  result.insert(QStringLiteral("local"),
                info.account_provider == models::AccountProvider::kLocal);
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

QVariantList MailController::contacts(int account_index) const {
  QVariantList result;
  if (account_index < 0 ||
      account_index >= static_cast<int>(account_entries_.size())) {
    return result;
  }
  utils::MailsyncHandler handler;
  QString error;
  const std::vector<utils::MailsyncContact> contacts = handler.FetchContacts(
      account_entries_[account_index].info, kMaxContacts, &error);
  if (!error.isEmpty()) {
    qWarning().noquote() << "Could not read contacts:" << error;
  }
  result.reserve(static_cast<qsizetype>(contacts.size()));
  for (const utils::MailsyncContact& contact : contacts) {
    QVariantMap entry;
    entry.insert(QStringLiteral("name"), contact.name);
    entry.insert(QStringLiteral("email"), contact.email);
    entry.insert(QStringLiteral("refs"), contact.refs);
    result.append(entry);
  }
  return result;
}

QVariantMap MailController::attachmentInfo(const QUrl& url) const {
  QVariantMap result;
  if (!url.isLocalFile()) {
    return result;
  }
  const QFileInfo info(url.toLocalFile());
  if (!info.isFile()) {
    return result;
  }
  const QMimeType type = QMimeDatabase().mimeTypeForFile(info);
  result.insert(QStringLiteral("path"), info.absoluteFilePath());
  result.insert(QStringLiteral("name"), info.fileName());
  result.insert(QStringLiteral("size"), info.size());
  result.insert(QStringLiteral("sizeText"),
                QLocale().formattedDataSize(info.size()));
  result.insert(QStringLiteral("iconName"), type.iconName());
  result.insert(QStringLiteral("fallbackIconName"), type.genericIconName());
  return result;
}

void MailController::StartLoad(bool sync) {
  // MailSync is sending; the load follows (FinishSend).
  if (sending_) {
    pending_sync_ = pending_sync_ || sync;
    return;
  }
  if (load_in_progress_) {
    // The running load may have read the accounts before what changed.
    pending_sync_ = pending_sync_ || sync;
    pending_load_ = true;
    return;
  }
  load_in_progress_ = true;
  syncing_ = sync;
  SetBusy(true);
  SetStatus(sync ? tr("Syncing…")
                 : tr("Loading cached mail…"));
  // GOA gives account passwords and tokens only from an unlocked keyring.
  WithKeyring([this, sync]() { RunLoad(sync); });
}

void MailController::RunLoad(bool sync) {
  // Status lines from the worker go through the event loop.
  QPointer<MailController> self(this);
  auto report = [self](const QString& status) {
    QMetaObject::invokeMethod(
        qApp,
        [self, status]() {
          if (self) {
            self->SetStatus(status);
          }
        },
        Qt::QueuedConnection);
  };

  auto* watcher = new QFutureWatcher<std::vector<AccountEntry>>(this);
  connect(watcher, &QFutureWatcher<std::vector<AccountEntry>>::finished, this,
          [this, watcher]() {
            std::vector<AccountEntry> entries = watcher->result();
            watcher->deleteLater();
            load_in_progress_ = false;
            syncing_ = false;
            ApplyEntries(std::move(entries));
            StartNextSend();

            if (pending_sync_ || pending_load_) {
              const bool sync_next = std::exchange(pending_sync_, false);
              pending_load_ = false;
              StartLoad(sync_next);
            }
          });
  load_future_ = QtConcurrent::run(&MailController::LoadEntries, sync,
                                   cancel_, report);
  watcher->setFuture(load_future_);
}

std::vector<MailController::AccountEntry> MailController::LoadEntries(
    bool sync, std::shared_ptr<std::atomic_bool> cancel,
    const std::function<void(const QString&)>& report) {
  std::vector<AccountEntry> entries;

  report(tr("Fetching GOA accounts…"));
  utils::GoaAccountHandler goa_handler;
  std::vector<models::AccountInfo> infos = goa_handler.FetchGOAAccounts();
  // Then the accounts added in GXDE Mail.
  QString local_error;
  std::vector<models::AccountInfo> local_infos =
      utils::LocalAccountStore().Load(true, &local_error);
  if (!local_error.isEmpty()) {
    qWarning().noquote() << local_error;
  }
  infos.insert(infos.end(), std::make_move_iterator(local_infos.begin()),
               std::make_move_iterator(local_infos.end()));

  const QString mailsync_binary = utils::MailsyncHandler::FindMailsyncBinary();
  utils::MailsyncHandler mailsync_handler;

  for (const models::AccountInfo& info : infos) {
    if (cancel->load()) {
      break;
    }
    AccountEntry entry;
    entry.info = info;

    const bool oauth2 = info.imap_auth_type == models::AuthType::kOauth2Auth;
    const bool can_sync =
        !mailsync_binary.isEmpty() &&
        (oauth2 ? !info.account_path.isEmpty() : !info.password.isEmpty());
    if (sync && can_sync) {
      report(tr("Syncing %1…").arg(info.email));
      QString sync_error;
      mailsync_handler.FetchReceivedMessages(info, &sync_error, cancel.get());
      if (!sync_error.isEmpty()) {
        entry.sync_error = sync_error;
      }
    } else if (sync) {
      entry.sync_error = mailsync_binary.isEmpty()
                             ? tr("mailsync binary not found")
                             : tr("credentials unavailable");
    }

    QString labels_error;
    entry.labels = mailsync_handler.FetchLabelsWithMessages(
        info, kMaxMessagesPerLabel, &labels_error);
    if (!labels_error.isEmpty() && entry.sync_error.isEmpty()) {
      entry.sync_error = labels_error;
    }
    entries.push_back(std::move(entry));
  }
  return entries;
}

void MailController::ApplyEntries(std::vector<AccountEntry> entries) {
  // Remember the selection by ID; the indexes change with the new data.
  const auto string_at = [](const QVariantList& list, int index,
                            const QString& key) {
    return index >= 0 && index < list.size()
               ? list[index].toMap().value(key).toString()
               : QString();
  };
  const QString account_id =
      !select_account_id_.isEmpty()
          ? std::exchange(select_account_id_, QString())
          : string_at(accounts_, account_index_, QStringLiteral("id"));
  const QString label_id = string_at(labels_, label_index_, QStringLiteral("id"));
  const QString message_id =
      string_at(messages_, message_index_, QStringLiteral("id"));
  const bool first_load = account_entries_.empty();

  account_entries_ = std::move(entries);
  accounts_.clear();
  QString first_error;
  for (const AccountEntry& entry : account_entries_) {
    QVariantMap account = AccountToVariant(entry.info);
    account.insert(QStringLiteral("error"), entry.sync_error);
    accounts_.push_back(account);
    if (first_error.isEmpty() && !entry.sync_error.isEmpty()) {
      first_error = entry.sync_error;
    }
  }

  // Account: the same one, else the first.
  account_index_ = account_entries_.empty() ? -1 : 0;
  for (int i = 0; i < static_cast<int>(account_entries_.size()); ++i) {
    if (account_entries_[i].info.id == account_id) {
      account_index_ = i;
      break;
    }
  }

  // Label: the same one, else the inbox, else the first.
  labels_.clear();
  label_index_ = -1;
  if (account_index_ >= 0) {
    const auto& labels = account_entries_[account_index_].labels;
    int inbox = -1;
    for (int i = 0; i < static_cast<int>(labels.size()); ++i) {
      labels_.push_back(LabelToVariant(labels[i]));
      if (labels[i].id == label_id && !label_id.isEmpty()) {
        label_index_ = i;
      }
      if (inbox < 0 && labels[i].role == QStringLiteral("inbox")) {
        inbox = i;
      }
    }
    if (label_index_ < 0 && !labels.empty()) {
      label_index_ = inbox >= 0 ? inbox : 0;
    }
  }

  // Message: the same one; on the first load, the newest.
  messages_.clear();
  ++messages_generation_;
  const int old_message_index = message_index_;
  message_index_ = -1;
  if (label_index_ >= 0) {
    const auto& label = account_entries_[account_index_].labels[label_index_];
    for (int i = 0; i < static_cast<int>(label.messages.size()); ++i) {
      messages_.push_back(MessageToVariant(label.messages[i]));
      if (label.messages[i].id == message_id && !message_id.isEmpty()) {
        message_index_ = i;
      }
    }
  }
  const bool same_message = message_index_ >= 0;
  if (!same_message && (first_load || old_message_index < 0) &&
      !messages_.isEmpty()) {
    message_index_ = 0;
  }

  SetStatus(first_error.isEmpty() ? tr("Ready") : first_error);
  SetBusy(false);
  emit accountsChanged();
  emit accountIndexChanged();
  emit labelsChanged();
  emit labelIndexChanged();
  emit messagesChanged();
  emit messageIndexChanged();

  if (same_message) {
    // The reader keeps showing the body; fetch it now if it waited for the
    // sync.
    if (body_fetch_pending_) {
      LoadSelectedBody();
    }
  } else {
    LoadSelectedBody();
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
  ++messages_generation_;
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
  ++messages_generation_;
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
  body_fetch_pending_ = false;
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
  body_.is_plaintext = true;

  if (syncing_ || sending_) {
    // MailSync is syncing this database, or sending; ApplyEntries() fetches
    // the body once it is done.
    body_fetch_pending_ = true;
    body_.body = sending_ ? tr("Waiting for the message to be sent…")
                          : tr("Waiting for the sync to finish…");
    emit selectedMessageChanged();
    return;
  }
  body_fetch_pending_ = false;

  body_.body = tr("Fetching message body…");
  emit selectedMessageChanged();

  body_fetch_in_progress_ = true;
  SetStatus(tr("Fetching message body…"));
  WithKeyring([this, info, message_id]() {
    FetchBodyFromServer(info, message_id);
  });
}

void MailController::FetchBodyFromServer(const models::AccountInfo& info,
                                         const QString& message_id) {
  QString token_url;
  if (info.imap_auth_type == models::AuthType::kOauth2Auth) {
    if (info.account_path.isEmpty()) {
      body_fetch_in_progress_ = false;
      SetStatus(tr("Ready"));
      body_.body =
          tr("GOA account has no D-Bus path for token refresh");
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
      SetStatus(tr("Ready"));
      body_.body = tr("could not start the GOA token endpoint: %1")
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
            SetStatus(tr("Ready"));

            if (!result.error.isEmpty() || result.body.body.isEmpty()) {
              body_.body =
                  result.error.isEmpty()
                      ? tr("message body is not cached yet")
                      : result.error;
              body_.is_plaintext = true;
            } else {
              body_ = result.body;
            }
            StartNextSend();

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

QString MailController::send(int account_index, const QVariantMap& message) {
  if (account_index < 0 ||
      account_index >= static_cast<int>(account_entries_.size())) {
    return {};
  }
  const auto addresses = [](const QVariant& value) {
    std::vector<utils::MailsyncAddress> result;
    for (const QVariant& item : value.toList()) {
      const QVariantMap map = item.toMap();
      utils::MailsyncAddress address{
          map.value(QStringLiteral("name")).toString().trimmed(),
          map.value(QStringLiteral("email")).toString().trimmed()};
      if (!address.email.isEmpty()) {
        result.push_back(std::move(address));
      }
    }
    return result;
  };

  PendingSend pending;
  pending.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
  pending.info = account_entries_[account_index].info;
  pending.message.to = addresses(message.value(QStringLiteral("to")));
  pending.message.cc = addresses(message.value(QStringLiteral("cc")));
  pending.message.bcc = addresses(message.value(QStringLiteral("bcc")));
  pending.message.subject = message.value(QStringLiteral("subject")).toString();
  pending.message.html = message.value(QStringLiteral("html")).toString();
  for (const QVariant& path :
       message.value(QStringLiteral("attachments")).toList()) {
    pending.message.attachments.append(path.toString());
  }

  const QString id = pending.id;
  send_queue_.push_back(std::move(pending));
  emit sendingChanged();
  StartNextSend();
  return id;
}

void MailController::StartNextSend() {
  if (sending_ || send_queue_.empty() || load_in_progress_ ||
      body_fetch_in_progress_) {
    return;
  }
  PendingSend next = std::move(send_queue_.front());
  send_queue_.pop_front();
  sending_ = true;
  SetBusy(true);
  SetStatus(tr("Sending…"));
  WithKeyring([this, next]() { RunSend(next); });
}

void MailController::RunSend(PendingSend next) {
  auto* watcher = new QFutureWatcher<SendResult>(this);
  QString token_url;
  if (next.info.imap_auth_type == models::AuthType::kOauth2Auth) {
    if (next.info.account_path.isEmpty()) {
      watcher->deleteLater();
      FinishSend(next.id, false,
                 tr("GOA account has no D-Bus path for token refresh"));
      return;
    }
    // Lives as long as the send: the watcher owns it.
    utils::GoaAccountHandler goa_handler;
    const QString account_path = next.info.account_path;
    auto* token_server = new utils::GoaTokenServer(
        [goa_handler, account_path](int* expires_in) {
          return goa_handler.FetchOAuth2AccessToken(account_path, expires_in);
        },
        watcher);
    QString server_error;
    if (!token_server->Start(&server_error)) {
      watcher->deleteLater();
      FinishSend(next.id, false,
                 tr("could not start the GOA token endpoint: %1")
                     .arg(server_error));
      return;
    }
    token_url = token_server->url();
  }

  const QString id = next.id;
  connect(watcher, &QFutureWatcher<SendResult>::finished, this,
          [this, watcher, id]() {
            const SendResult result = watcher->result();
            watcher->deleteLater();
            FinishSend(id, result.sent, result.error);
          });
  send_future_ = QtConcurrent::run(
      [info = next.info, message = std::move(next.message), token_url,
       cancel = cancel_]() {
        SendResult result;
        // MailSync only retries quietly when GOA has no token for it, e.g.
        // while the keyring is locked; find that out first.
        if (info.imap_auth_type == models::AuthType::kOauth2Auth &&
            utils::GoaAccountHandler()
                .FetchOAuth2AccessToken(info.account_path, nullptr)
                .isEmpty()) {
          result.error = tr(
              "GNOME Online Accounts could not sign in to the account; unlock "
              "the keyring, or sign in again in the Online Accounts settings");
          return result;
        }
        utils::MailsyncHandler handler;
        result.sent = handler.SendMessageBlocking(info, message, token_url,
                                                  &result.error, cancel.get());
        return result;
      });
  watcher->setFuture(send_future_);
}

void MailController::FinishSend(const QString& id, bool sent,
                                const QString& error) {
  sending_ = false;
  qInfo().noquote() << (sent ? QStringLiteral("Sent message %1").arg(id)
                             : QStringLiteral("Could not send message %1: %2")
                                   .arg(id, error));
  emit sendFinished(id, sent, error);
  if (!send_queue_.empty()) {
    StartNextSend();
    return;
  }
  emit sendingChanged();
  SetBusy(false);
  // Reads the sent message into Sent, and runs a sync asked for meanwhile.
  const bool sync = pending_sync_;
  pending_sync_ = false;
  pending_load_ = false;
  StartLoad(sync);
}

void MailController::guessServers(const QString& email) {
  const QString domain = email.section(u'@', 1).trimmed().toLower();
  if (domain.isEmpty() || !domain.contains(u'.')) {
    return;
  }
  if (const auto provider = utils::MailProviders::ForDomain(domain)) {
    emit serversGuessed(email, ProviderToVariant(*provider, true));
    return;
  }
  // A domain of its own may have its mail at a known provider.
  auto* lookup = new QDnsLookup(QDnsLookup::MX, domain, this);
  connect(lookup, &QDnsLookup::finished, this, [this, lookup, email, domain]() {
    lookup->deleteLater();
    QStringList hosts;
    for (const QDnsMailExchangeRecord& record : lookup->mailExchangeRecords()) {
      hosts.append(record.exchange());
    }
    if (const auto provider = utils::MailProviders::ForMxHosts(hosts)) {
      emit serversGuessed(email, ProviderToVariant(*provider, true));
    } else {
      emit serversGuessed(
          email, ProviderToVariant(utils::MailProviders::Guess(domain), false));
    }
  });
  lookup->lookup();
}

QVariantMap MailController::accountSettings(const QString& id) const {
  for (const AccountEntry& entry : account_entries_) {
    const models::AccountInfo& info = entry.info;
    if (info.id != id ||
        info.account_provider != models::AccountProvider::kLocal) {
      continue;
    }
    QVariantMap result;
    result.insert(QStringLiteral("id"), info.id);
    result.insert(QStringLiteral("name"), info.full_name);
    result.insert(QStringLiteral("email"), info.email);
    result.insert(QStringLiteral("imapHost"), info.imap_addr);
    result.insert(QStringLiteral("imapPort"), info.imap_port);
    result.insert(QStringLiteral("imapSecurity"),
                  static_cast<int>(info.imap_security));
    result.insert(QStringLiteral("imapUser"), info.imap_user_name);
    result.insert(QStringLiteral("smtpHost"), info.smtp_addr);
    result.insert(QStringLiteral("smtpPort"), info.smtp_port);
    result.insert(QStringLiteral("smtpSecurity"),
                  static_cast<int>(info.smtp_security));
    result.insert(QStringLiteral("smtpUser"), info.smtp_user_name);
    result.insert(QStringLiteral("smtpSamePassword"),
                  info.smtp_password == info.imap_password);
    result.insert(QStringLiteral("allowInsecure"), info.imap_allow_unsafe_ssl);
    return result;
  }
  return {};
}

QString MailController::saveAccount(const QVariantMap& settings) {
  const QString request = QUuid::createUuid().toString(QUuid::WithoutBraces);
  const auto text = [&settings](const char* key) {
    return settings.value(QString::fromLatin1(key)).toString().trimmed();
  };

  models::AccountInfo info;
  info.id = text("id");
  info.account_provider = models::AccountProvider::kLocal;
  info.provider_type = QStringLiteral("imap");
  info.full_name = text("name");
  info.email = text("email");
  info.imap_addr = text("imapHost");
  info.imap_port = settings.value(QStringLiteral("imapPort")).toInt();
  info.imap_security = static_cast<models::ImapSecurity>(
      settings.value(QStringLiteral("imapSecurity")).toInt());
  info.imap_user_name = text("imapUser");
  info.imap_auth_type = models::AuthType::kPasswordAuth;
  info.smtp_addr = text("smtpHost");
  info.smtp_port = settings.value(QStringLiteral("smtpPort")).toInt();
  info.smtp_security = static_cast<models::SmtpSecurity>(
      settings.value(QStringLiteral("smtpSecurity")).toInt());
  info.smtp_user_name = text("smtpUser");
  info.smtp_auth_type = models::AuthType::kPasswordAuth;
  info.imap_allow_unsafe_ssl =
      settings.value(QStringLiteral("allowInsecure")).toBool();
  info.smtp_allow_unsafe_ssl = info.imap_allow_unsafe_ssl;
  // Passwords as typed: spaces may be part of them.
  info.imap_password = settings.value(QStringLiteral("imapPassword")).toString();
  const bool same_password =
      settings.value(QStringLiteral("smtpSamePassword")).toBool();
  info.smtp_password =
      same_password ? info.imap_password
                    : settings.value(QStringLiteral("smtpPassword")).toString();

  const auto fail = [this, &request](const QString& error) {
    // After the caller has the ID.
    QMetaObject::invokeMethod(
        this,
        [this, request, error]() {
          emit accountSaveFinished(request, false, error, QString(), QString());
        },
        Qt::QueuedConnection);
    return request;
  };

  // The same address twice would sync the same mail twice.  The local
  // accounts are checked again below: one just added may not be loaded yet.
  for (const AccountEntry& entry : account_entries_) {
    if (entry.info.id != info.id &&
        entry.info.email.compare(info.email, Qt::CaseInsensitive) == 0) {
      return fail(tr("%1 is set up already.").arg(info.email));
    }
  }
  if (info.id.isEmpty()) {
    info.id = utils::LocalAccountStore::NewId();
  }

  WithKeyring([this, request, info, same_password]() {
    auto* watcher = new QFutureWatcher<AccountSaveResult>(this);
    connect(watcher, &QFutureWatcher<AccountSaveResult>::finished, this,
            [this, watcher, request, id = info.id]() {
              const AccountSaveResult result = watcher->result();
              watcher->deleteLater();
              emit accountSaveFinished(request, result.saved, result.error,
                                       result.service, id);
              if (result.saved) {
                // Show it, with its mail.
                select_account_id_ = id;
                StartLoad(true);
              }
            });
    watcher->setFuture(QtConcurrent::run([info, same_password]() mutable {
      // One at a time, so that the check for the address sees the account
      // another save is adding.
      static std::mutex save_mutex;
      const std::lock_guard<std::mutex> lock(save_mutex);
      AccountSaveResult result;
      const utils::LocalAccountStore store;
      // An edited account keeps the passwords nobody typed.
      const bool keeps_password =
          info.imap_password.isEmpty() || info.smtp_password.isEmpty();
      for (const models::AccountInfo& stored :
           store.Load(keeps_password, &result.error)) {
        if (stored.id == info.id) {
          if (info.imap_password.isEmpty()) {
            info.imap_password = stored.imap_password;
          }
          if (info.smtp_password.isEmpty()) {
            info.smtp_password =
                same_password ? info.imap_password : stored.smtp_password;
          }
        } else if (stored.email.compare(info.email, Qt::CaseInsensitive) == 0) {
          result.error = tr("%1 is set up already.").arg(info.email);
          return result;
        }
      }
      if (!result.error.isEmpty()) {
        return result;
      }
      info.password = info.imap_password;

      const utils::MailsyncTestResult test =
          utils::MailsyncHandler().TestAccountBlocking(info);
      if (!test.ok) {
        result.error = test.message;
        result.service = test.service;
        qInfo().noquote() << "Account check failed:" << test.service
                          << test.error;
        return result;
      }
      result.saved = store.Save(info, &result.error);
      return result;
    }));
  });
  return request;
}

QString MailController::removeAccount(const QString& id) {
  // MailSync may be working on its data.
  if (load_in_progress_ || sending_ || !send_queue_.empty() ||
      body_fetch_in_progress_) {
    return tr("Wait until the sync or the sending is done, then try again.");
  }
  // From the store: an account just added may not be loaded yet.
  const utils::LocalAccountStore store;
  QString error;
  for (const models::AccountInfo& info : store.Load(false, &error)) {
    if (info.id != id) {
      continue;
    }
    if (!store.Remove(id, &error)) {
      return error;
    }
    utils::MailsyncHandler::RemoveAccountData(info);
    StartLoad(false);
    return {};
  }
  return error.isEmpty() ? tr("This account is not one added in GXDE Mail.")
                         : error;
}

void MailController::WithKeyring(std::function<void()> then) {
  if (!utils::KeyringUnlocker::IsLocked()) {
    then();
    return;
  }
  SetStatus(tr("Waiting for the keyring to be unlocked…"));
  keyring_unlocker_.EnsureUnlocked(
      [then = std::move(then)](bool /*unlocked*/) { then(); });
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
