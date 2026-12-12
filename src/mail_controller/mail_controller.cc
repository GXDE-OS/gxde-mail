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

#include <QBuffer>
#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDnsLookup>
#include <QDateTime>
#include <QDebug>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>
#include <QMimeDatabase>
#include <QPointer>
#include <QProcess>
#include <QQuickWebEngineProfile>
#include <QStandardPaths>
#include <QThread>
#include <QUuid>
#include <QVariantList>
#include <QVariantMap>
#include <QWebEngineUrlRequestJob>
#include <QWebEngineUrlScheme>
#include <QWebEngineUrlSchemeHandler>
#include <QtConcurrent/QtConcurrent>

#include <algorithm>
#include <utility>
#include <mutex>

#include "src/utils/background_sync/background_sync.h"
#include "src/utils/goa_account_handler/goa_account_handler.h"
#include "src/utils/local_account_store/local_account_store.h"
#include "src/utils/mail_providers/mail_providers.h"
#include "src/utils/mailto/mailto.h"
#include "src/utils/message_response/message_response.h"
#include "src/mail_controller/mail_controller.h"

namespace gxde {
namespace mail {
namespace controllers {

namespace {

constexpr int kMaxMessagesPerLabel = 50;
// How long the daemon gets to fetch a body that is not cached.
constexpr qint64 kBodyTimeoutMs = 30 * 1000;
// How long removing an account waits for the daemon to let go of it.
constexpr int kReleaseAccountTimeoutMs = 10 * 1000;
// Contacts offered when typing an address; the most used ones.
constexpr int kMaxContacts = 5000;
constexpr char kReaderScheme[] = "gxde-mail-reader";

QString PlainTextBodyHtml(const QString& text) {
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
  return prefix + text.toHtmlEscaped() + QStringLiteral("</pre></body></html>");
}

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

}  // namespace

// Serve the active message, and those quoted in the messages being written,
// each with its own inline images through an isolated origin. Passing the HTML
// through loadHtml would URL-encode it and hit Chromium's URL size limit with
// large embedded images.
class MailReaderSchemeHandler : public QWebEngineUrlSchemeHandler {
 public:
  MailReaderSchemeHandler() {
    QQuickWebEngineProfile::defaultProfile()->installUrlSchemeHandler(
        kReaderScheme, this);
  }

  ~MailReaderSchemeHandler() override {
    QQuickWebEngineProfile::defaultProfile()->removeUrlSchemeHandler(this);
  }

  void SetBody(const utils::MailsyncBody& body) {
    RemovePage(url_);
    url_ = body.body.isEmpty() ? QUrl() : AddPage(body);
  }

  // Returns the URL of the page, which stays until RemovePage().
  QUrl AddPage(const utils::MailsyncBody& body) {
    QUrl url;
    url.setScheme(QString::fromLatin1(kReaderScheme));
    url.setHost(QUuid::createUuid().toString(QUuid::Id128));
    url.setPath(QStringLiteral("/body"));
    const QString html =
        body.is_plaintext
            ? PlainTextBodyHtml(body.body)
            : utils::MailsyncHandler::ResolveInlineImages(body, url);
    pages_.insert(url.host(), {url, html.toUtf8(), body.inline_images});
    return url;
  }

  void RemovePage(const QUrl& url) { pages_.remove(url.host()); }

  QUrl url() const { return url_; }

  void requestStarted(QWebEngineUrlRequestJob* job) override {
    const QUrl requested = job->requestUrl();
    const auto page = pages_.constFind(requested.host());
    if (page == pages_.cend() || job->requestMethod() != "GET") {
      job->fail(QWebEngineUrlRequestJob::RequestDenied);
      return;
    }
    if (requested == page->url) {
      auto* buffer = new QBuffer(job);
      buffer->setData(page->html);
      buffer->open(QIODevice::ReadOnly);
      job->reply("text/html; charset=utf-8", buffer);
      return;
    }

    const QUrl initiator = job->initiator();
    const QString path = requested.path();
    const QString prefix = QStringLiteral("/image/");
    bool valid_index = false;
    const qsizetype index = path.mid(prefix.size()).toLongLong(&valid_index);
    if (initiator.scheme() == page->url.scheme() &&
        initiator.host() == page->url.host() && path.startsWith(prefix) &&
        valid_index && index >= 0 && index < page->images.size()) {
      const auto& image = page->images.at(index);
      auto* file = new QFile(image.path, job);
      if (file->open(QIODevice::ReadOnly)) {
        job->reply(image.mime_type, file);
        return;
      }
      delete file;
    }
    job->fail(QWebEngineUrlRequestJob::UrlNotFound);
  }

 private:
  struct Page {
    QUrl url;
    QByteArray html;
    QList<utils::MailsyncInlineImage> images;
  };

  // By the host of their URLs.
  QHash<QString, Page> pages_;
  // The active message's.
  QUrl url_;
};

void MailController::RegisterReaderScheme() {
  QWebEngineUrlScheme scheme(kReaderScheme);
  scheme.setSyntax(QWebEngineUrlScheme::Syntax::Host);
  QWebEngineUrlScheme::registerScheme(scheme);
}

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

MailController::MailController(QObject* parent)
    : QObject(parent), reader_(std::make_unique<MailReaderSchemeHandler>()) {
  online_accounts_timer_.setSingleShot(true);
  online_accounts_timer_.setInterval(800);
  connect(&online_accounts_timer_, &QTimer::timeout, this, [this]() {
    const QString added = std::exchange(online_account_added_, QString());
    if (!added.isEmpty()) {
      select_account_id_ = added;
      emit onlineAccountAdded(added);
    }
    StartLoad();
  });

  // Mail came in, or went: reload what the daemon wrote to the cache.
  reload_timer_.setSingleShot(true);
  reload_timer_.setInterval(300);
  connect(&reload_timer_, &QTimer::timeout, this, &MailController::StartLoad);
  const auto reload_soon = [this]() {
    if (!reload_timer_.isActive()) {
      reload_timer_.start();
    }
  };
  connect(&daemon_, &utils::DaemonClient::mailChanged, this, reload_soon);
  connect(&daemon_, &utils::DaemonClient::errorsChanged, this, reload_soon);
  connect(&daemon_, &utils::DaemonClient::connected, this, reload_soon);
  connect(&daemon_, &utils::DaemonClient::taskFinished, this,
          [this](const QString& id, bool done, const QString& error) {
            // Queued from another window, or before this one started.
            const auto it = changes_.find(id);
            if (it == changes_.end()) {
              return;
            }
            const QString failure = *it;
            changes_.erase(it);
            if (!done) {
              qWarning().noquote() << failure << error;
              emit changeFailed(failure, error);
            }
          });
  connect(&daemon_, &utils::DaemonClient::sendFinished, this,
          &MailController::FinishSend);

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
    // A new account: show it.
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
  // The daemon goes on sending; only the workers here stop.
  cancel_->store(true);
  for (const auto& save_cancel : std::as_const(save_cancels_)) {
    save_cancel->store(true);
  }
  save_cancels_.clear();
  load_future_.waitForFinished();
  body_future_.waitForFinished();
}

bool MailController::Claim() {
  QDBusConnection bus = QDBusConnection::sessionBus();
  if (!bus.isConnected()) {
    return true;
  }

  const QString path = QString::fromLatin1(utils::kAppPath);
  bus.registerObject(path, this, QDBusConnection::ExportScriptableSlots);
  const QDBusReply<QDBusConnectionInterface::RegisterServiceReply> reply =
      bus.interface()->registerService(
          QString::fromLatin1(utils::kAppService),
          QDBusConnectionInterface::DontQueueService,
          QDBusConnectionInterface::DontAllowReplacement);
  if (reply.isValid() &&
      reply.value() == QDBusConnectionInterface::ServiceNotRegistered) {
    bus.unregisterObject(path);
    return false;
  }
  return true;
}

void MailController::Connect() {
  utils::BackgroundSync::UpdateAutostart();
  daemon_.EnsureRunning();
}

bool MailController::backgroundSync() const {
  return utils::BackgroundSync::IsEnabled();
}

void MailController::setBackgroundSync(bool enabled) {
  if (enabled == backgroundSync()) {
    return;
  }
  QString error;
  if (!utils::BackgroundSync::SetEnabled(enabled, &error)) {
    SetStatus(error);
  }
  emit backgroundSyncChanged();
}

void MailController::OpenMessage(const QString& account_id,
                                 const QString& message_id,
                                 const QString& activation_token) {
  // Lets the window come to the front on Wayland.
  if (!activation_token.isEmpty()) {
    qputenv("XDG_ACTIVATION_TOKEN", activation_token.toUtf8());
  }
  openMessage(account_id, message_id);
  emit activateRequested();
}

void MailController::Activate(const QString& activation_token) {
  // Lets the window come to the front on Wayland.
  if (!activation_token.isEmpty()) {
    qputenv("XDG_ACTIVATION_TOKEN", activation_token.toUtf8());
  }
  emit activateRequested();
}

void MailController::Compose(const QString& link,
                             const QString& activation_token) {
  // Lets the new window come to the front on Wayland.
  if (!activation_token.isEmpty()) {
    qputenv("XDG_ACTIVATION_TOKEN", activation_token.toUtf8());
  }
  compose(link);
}

void MailController::compose(const QString& link) {
  emit composeRequested(utils::ParseMailto(link));
}

void MailController::openMessage(const QString& account_id,
                                 const QString& message_id) {
  opened_message_ = {account_id, message_id};
  opening_message_ = true;
  // The message may be newer than the mail loaded.
  StartLoad();
}

void MailController::SelectOpenedMessage() {
  if (!opening_message_ || load_in_progress_) {
    return;
  }
  opening_message_ = false;
  const auto& [account_id, message_id] = opened_message_;
  for (int i = 0; i < static_cast<int>(account_entries_.size()); ++i) {
    if (account_entries_[i].info.id == account_id) {
      setAccountIndex(i);
      break;
    }
  }
  for (int i = 0; i < labels_.size(); ++i) {
    if (labels_[i].toMap().value(QStringLiteral("role")).toString() ==
        QStringLiteral("inbox")) {
      setLabelIndex(i);
      break;
    }
  }
  for (int i = 0; i < messages_.size(); ++i) {
    if (messages_[i].toMap().value(QStringLiteral("id")).toString() ==
        message_id) {
      setMessageIndex(i);
      return;
    }
  }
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

QString MailController::to() const {
  if (!body_.to.isEmpty()) {
    return body_.to;
  }
  if (message_index_ >= 0 && message_index_ < messages_.size()) {
    return messages_[message_index_]
        .toMap()
        .value(QStringLiteral("to"))
        .toString();
  }
  return {};
}

QString MailController::cc() const {
  if (!body_.cc.isEmpty()) {
    return body_.cc;
  }
  if (message_index_ >= 0 && message_index_ < messages_.size()) {
    return messages_[message_index_]
        .toMap()
        .value(QStringLiteral("cc"))
        .toString();
  }
  return {};
}

QString MailController::bcc() const {
  if (!body_.bcc.isEmpty()) {
    return body_.bcc;
  }
  if (message_index_ >= 0 && message_index_ < messages_.size()) {
    return messages_[message_index_]
        .toMap()
        .value(QStringLiteral("bcc"))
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

QUrl MailController::bodyUrl() const { return reader_->url(); }

bool MailController::bodyFetching() const {
  return static_cast<bool>(body_cancel_);
}

bool MailController::canRespond() const {
  return message_index_ >= 0 && !bodyFetching();
}

bool MailController::bodyIsPlaintext() const { return body_.is_plaintext; }

QVariantList MailController::attachments() const {
  QVariantList result;
  result.reserve(body_.attachments.size());
  const QMimeDatabase db;
  const QLocale locale;
  for (const utils::MailsyncAttachment& attachment : body_.attachments) {
    QMimeType mime = db.mimeTypeForName(attachment.content_type);
    if (!mime.isValid() || mime.isDefault()) {
      mime = db.mimeTypeForFile(attachment.filename,
                                QMimeDatabase::MatchExtension);
    }
    QVariantMap item;
    item.insert(QStringLiteral("id"), attachment.id);
    item.insert(QStringLiteral("name"), attachment.filename);
    item.insert(QStringLiteral("size"), attachment.size);
    item.insert(QStringLiteral("sizeText"),
                locale.formattedDataSize(attachment.size));
    item.insert(QStringLiteral("contentType"), attachment.content_type);
    item.insert(QStringLiteral("path"), attachment.path);
    item.insert(QStringLiteral("downloaded"), !attachment.path.isEmpty());
    item.insert(QStringLiteral("iconName"), mime.iconName());
    item.insert(QStringLiteral("fallbackIconName"), mime.genericIconName());
    result.append(item);
  }
  return result;
}

QString MailController::status() const { return status_; }

bool MailController::busy() const { return busy_; }

bool MailController::loaded() const { return loaded_; }

bool MailController::sending() const {
  return !sends_.isEmpty();
}

void MailController::setAccountIndex(int index) {
  if (index < 0 || index >= static_cast<int>(account_entries_.size()) ||
      index == account_index_) {
    return;
  }
  account_index_ = index;
  emit accountIndexChanged();
  RebuildLabels();
}

void MailController::setLabelIndex(int index) {
  if (index < 0 || index >= labels_.size() || index == label_index_) {
    return;
  }
  label_index_ = index;
  emit labelIndexChanged();
  RebuildMessages();
}

void MailController::setMessageIndex(int index) {
  if (index < 0 || index >= messages_.size() || index == message_index_) {
    return;
  }
  message_index_ = index;
  emit messageIndexChanged();
  LoadSelectedBody();
}

void MailController::refresh() {
  daemon_.Refresh();
  StartLoad();
}

void MailController::reload() { StartLoad(); }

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
  // Shown in GXDE Mail alone: the user's name for it, empty for its own, and
  // its picture, empty for the letter.
  const utils::AccountProfile profile = profiles_.profiles.value(info.id);
  result.insert(QStringLiteral("displayName"), profile.display_name);
  const QString avatar = utils::AccountProfileStore::AvatarPath(profile);
  result.insert(QStringLiteral("avatar"),
                avatar.isEmpty() ? system_avatar_
                                 : QUrl::fromLocalFile(avatar).toString());
  // Whether the picture is its own, rather than the user's on this computer.
  result.insert(QStringLiteral("ownAvatar"), !avatar.isEmpty());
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
  // The path as the server has it, which finds the label's messages, and as
  // it is shown.
  result.insert(QStringLiteral("path"), label.path);
  result.insert(QStringLiteral("name"),
                utils::MailsyncHandler::DecodeFolderPath(label.path));
  result.insert(QStringLiteral("role"), label.role);
  result.insert(QStringLiteral("count"), label.total_messages);
  // "label", "folder", or "unread" for the messages not read yet.
  result.insert(QStringLiteral("source"), label.source);
  // As a message's labels name it; see utils::MailsyncMessage.
  result.insert(QStringLiteral("key"),
                label.role == QStringLiteral("inbox")       ? QStringLiteral("\\Inbox")
                : label.role == QStringLiteral("important") ? QStringLiteral("\\Important")
                                                            : label.path);
  return result;
}

QVariantMap MailController::ServerLabel(int label_index) const {
  if (label_index < 0 || label_index >= labels_.size()) {
    return {};
  }
  const QVariantMap label = labels_[label_index].toMap();
  if (label.value(QStringLiteral("source")).toString() ==
      QStringLiteral("unread")) {
    return {};
  }
  return label;
}

bool MailController::usesLabels() const {
  return std::any_of(labels_.cbegin(), labels_.cend(), [](const QVariant& label) {
    return label.toMap().value(QStringLiteral("source")).toString() ==
           QStringLiteral("label");
  });
}

QString MailController::QueueChange(const QJsonObject& task,
                                    const QString& failure) {
  if (account_index_ < 0 ||
      account_index_ >= static_cast<int>(account_entries_.size())) {
    return tr("There is no account.");
  }
  const QString id = QUuid::createUuid().toString(QUuid::Id128);
  changes_.insert(id, failure);
  daemon_.QueueTask(id, account_entries_[account_index_].info.id, task);
  return {};
}

QString MailController::createFolder(const QString& name) {
  const QString trimmed = name.trimmed();
  if (trimmed.isEmpty()) {
    return tr("Enter a name.");
  }
  for (const QVariant& label : labels_) {
    if (label.toMap().value(QStringLiteral("name")).toString() == trimmed) {
      return tr("“%1” is there already.").arg(trimmed);
    }
  }
  QJsonObject task;
  task.insert(QStringLiteral("__cls"), QStringLiteral("SyncbackCategoryTask"));
  task.insert(QStringLiteral("path"),
              utils::MailsyncHandler::EncodeFolderPath(trimmed));
  return QueueChange(task, tr("Could not create “%1”").arg(trimmed));
}

QString MailController::renameFolder(int label_index, const QString& name) {
  const QVariantMap label = ServerLabel(label_index);
  if (label.isEmpty() || !label.value(QStringLiteral("role")).toString().isEmpty()) {
    return tr("This one cannot be renamed.");
  }
  const QString old_name = label.value(QStringLiteral("name")).toString();
  const QString trimmed = name.trimmed();
  if (trimmed.isEmpty()) {
    return tr("Enter a name.");
  }
  if (trimmed == old_name) {
    return {};
  }
  for (const QVariant& other : labels_) {
    if (other.toMap().value(QStringLiteral("name")).toString() == trimmed) {
      return tr("“%1” is there already.").arg(trimmed);
    }
  }
  QJsonObject task;
  task.insert(QStringLiteral("__cls"), QStringLiteral("SyncbackCategoryTask"));
  task.insert(QStringLiteral("path"),
              utils::MailsyncHandler::EncodeFolderPath(trimmed));
  task.insert(QStringLiteral("existingPath"),
              label.value(QStringLiteral("path")).toString());
  return QueueChange(task, tr("Could not rename “%1”").arg(old_name));
}

QString MailController::deleteFolder(int label_index) {
  const QVariantMap label = ServerLabel(label_index);
  if (label.isEmpty() || !label.value(QStringLiteral("role")).toString().isEmpty()) {
    return tr("This one cannot be deleted.");
  }
  QJsonObject task;
  task.insert(QStringLiteral("__cls"), QStringLiteral("DestroyCategoryTask"));
  task.insert(QStringLiteral("path"), label.value(QStringLiteral("path")).toString());
  return QueueChange(task, tr("Could not delete “%1”")
                               .arg(label.value(QStringLiteral("name")).toString()));
}

namespace {

// A label or folder as MailSync's tasks name it.
QJsonObject TaskLabel(const QVariantMap& label) {
  QJsonObject result;
  result.insert(QStringLiteral("id"), label.value(QStringLiteral("id")).toString());
  result.insert(QStringLiteral("path"), label.value(QStringLiteral("path")).toString());
  result.insert(QStringLiteral("role"), label.value(QStringLiteral("role")).toString());
  return result;
}

}  // namespace

void MailController::setMessageLabel(const QString& message_id, int label_index,
                                     bool on) {
  const QVariantMap label = ServerLabel(label_index);
  if (label.isEmpty() || message_id.isEmpty()) {
    return;
  }
  QJsonObject task;
  task.insert(QStringLiteral("__cls"), QStringLiteral("ChangeLabelsTask"));
  task.insert(QStringLiteral("messageIds"), QJsonArray{message_id});
  task.insert(QStringLiteral("labelsToAdd"),
              on ? QJsonArray{TaskLabel(label)} : QJsonArray());
  task.insert(QStringLiteral("labelsToRemove"),
              on ? QJsonArray() : QJsonArray{TaskLabel(label)});
  const QString error = QueueChange(task, tr("Could not change the labels"));
  if (!error.isEmpty()) {
    emit changeFailed(tr("Could not change the labels"), error);
  }
}

void MailController::moveMessage(const QString& message_id, int label_index) {
  const QVariantMap folder = ServerLabel(label_index);
  if (folder.isEmpty() || message_id.isEmpty()) {
    return;
  }
  QJsonObject task;
  task.insert(QStringLiteral("__cls"), QStringLiteral("ChangeFolderTask"));
  task.insert(QStringLiteral("messageIds"), QJsonArray{message_id});
  task.insert(QStringLiteral("folder"), TaskLabel(folder));
  // Out of the folder shown, rather than out of every one it is in.
  const QVariantMap current = ServerLabel(label_index_);
  if (current.value(QStringLiteral("source")).toString() ==
      QStringLiteral("folder")) {
    task.insert(QStringLiteral("sourceFolderIds"),
                QJsonArray{current.value(QStringLiteral("id")).toString()});
  }
  const QString error = QueueChange(task, tr("Could not move the message"));
  if (!error.isEmpty()) {
    emit changeFailed(tr("Could not move the message"), error);
  }
}

QVariantMap MailController::MessageToVariant(
    const utils::MailsyncMessage& message) const {
  QVariantMap result;
  result.insert(QStringLiteral("id"), message.id);
  result.insert(QStringLiteral("labels"), message.labels);
  result.insert(QStringLiteral("folderIds"), message.folder_ids);
  result.insert(QStringLiteral("from"), message.from);
  result.insert(QStringLiteral("to"), message.to);
  result.insert(QStringLiteral("cc"), message.cc);
  result.insert(QStringLiteral("bcc"), message.bcc);
  result.insert(QStringLiteral("subject"), message.subject);
  result.insert(QStringLiteral("date"), message.date);
  result.insert(QStringLiteral("hasAttachments"), message.has_attachments);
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

bool MailController::openAttachment(const QString& path) {
  if (path.isEmpty()) {
    return false;
  }
  const bool owned = std::any_of(
      body_.attachments.cbegin(), body_.attachments.cend(),
      [&path](const utils::MailsyncAttachment& item) {
        return item.path == path;
      });
  if (!owned || !QFileInfo(path).isFile()) {
    return false;
  }
  return QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

QString MailController::saveAttachment(const QString& path,
                                       const QUrl& destination) const {
  if (path.isEmpty() || !destination.isLocalFile()) {
    return tr("Could not save the attachment.");
  }
  const bool owned = std::any_of(
      body_.attachments.cbegin(), body_.attachments.cend(),
      [&path](const utils::MailsyncAttachment& item) {
        return item.path == path;
      });
  if (!owned || !QFileInfo(path).isFile()) {
    return tr("The attachment is not cached on disk.");
  }
  const QString target = destination.toLocalFile();
  if (QFileInfo::exists(target) && !QFile::remove(target)) {
    return tr("Could not overwrite “%1”.").arg(QFileInfo(target).fileName());
  }
  if (!QFile::copy(path, target)) {
    return tr("Could not save “%1”.").arg(QFileInfo(target).fileName());
  }
  return {};
}

QUrl MailController::suggestedSaveUrl(const QString& filename) const {
  QString dir =
      QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
  if (dir.isEmpty()) {
    dir = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
  }
  const QString base = QFileInfo(filename).fileName();
  const QString name = base.isEmpty() ? QStringLiteral("attachment") : base;
  return QUrl::fromLocalFile(dir + u'/' + name);
}

void MailController::StartLoad() {
  if (load_in_progress_) {
    // The running load may have read the cache before what changed.
    pending_load_ = true;
    return;
  }
  load_in_progress_ = true;
  SetBusy(true);
  SetStatus(tr("Loading cached mail…"));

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
            ApplyEntries(std::move(entries));
            if (std::exchange(pending_load_, false)) {
              StartLoad();
            }
          });
  QString active_account_id;
  if (account_index_ >= 0 &&
      account_index_ < static_cast<int>(account_entries_.size())) {
    active_account_id = account_entries_[account_index_].info.id;
  }
  const QString active_label_id =
      label_index_ >= 0 && label_index_ < labels_.size()
          ? labels_[label_index_].toMap().value(QStringLiteral("id")).toString()
          : QString();
  const int active_limit =
      std::max(kMaxMessagesPerLabel, static_cast<int>(messages_.size()));

  load_future_ = QtConcurrent::run(&MailController::LoadEntries, cancel_,
                                   report, active_account_id, active_label_id,
                                   active_limit);
  watcher->setFuture(load_future_);
}

std::vector<MailController::AccountEntry> MailController::LoadEntries(
    std::shared_ptr<std::atomic_bool> cancel,
    const std::function<void(const QString&)>& report,
    const QString& active_account_id, const QString& active_label_id,
    int active_limit) {
  std::vector<AccountEntry> entries;

  report(tr("Fetching GOA accounts…"));
  utils::GoaAccountHandler goa_handler;
  std::vector<models::AccountInfo> infos = goa_handler.FetchGOAAccounts();
  // Then the accounts added in GXDE Mail; the daemon signs in to them, so
  // their passwords stay in the keyring.
  QString local_error;
  std::vector<models::AccountInfo> local_infos =
      utils::LocalAccountStore().Load(false, &local_error);
  if (!local_error.isEmpty()) {
    qWarning().noquote() << local_error;
  }
  infos.insert(infos.end(), std::make_move_iterator(local_infos.begin()),
               std::make_move_iterator(local_infos.end()));

  const QVariantMap sync_errors = utils::DaemonClient::Errors();
  // Asked of the system here, off the window's thread.
  const QString system_avatar = utils::AccountProfileStore::SystemAvatar();
  utils::MailsyncHandler mailsync_handler;
  for (const models::AccountInfo& info : infos) {
    if (cancel->load()) {
      break;
    }
    AccountEntry entry;
    entry.info = info;
    entry.sync_error = sync_errors.value(info.id).toString();
    entry.system_avatar = system_avatar;

    // A new account has no cache until the daemon synced it a while.
    const bool synced = QFileInfo::exists(
        utils::MailsyncHandler::DataDirectory(info) +
        QStringLiteral("/edgehill.db"));
    QString labels_error;
    if (synced) {
      const int limit =
          (!active_account_id.isEmpty() && info.id == active_account_id)
              ? active_limit
              : 0;
      entry.labels = mailsync_handler.FetchLabelsWithMessages(
          info, kMaxMessagesPerLabel, &labels_error,
          limit > 0 ? active_label_id : QString(), limit);
    }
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
  const int old_account_index = account_index_;
  const int old_label_index = label_index_;
  const int old_message_index = message_index_;
  const QVariantList prev_accounts = accounts_;
  const QVariantList prev_labels = labels_;
  const QVariantList prev_messages = messages_;

  account_entries_ = std::move(entries);
  system_avatar_ = account_entries_.empty()
                       ? QString()
                       : account_entries_.front().system_avatar;
  QString profiles_error;
  if (!profiles_.Load(&profiles_error)) {
    qWarning().noquote() << profiles_error;
  }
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
  const bool same_folder =
      !first_load && !account_id.isEmpty() && account_index_ >= 0 &&
      account_entries_[account_index_].info.id == account_id &&
      !label_id.isEmpty() && label_index_ >= 0 &&
      account_entries_[account_index_].labels[label_index_].id == label_id;
  if (!same_folder) {
    ++messages_generation_;
  }
  const bool same_message = message_index_ >= 0;
  if (!same_message && (first_load || old_message_index < 0) &&
      !messages_.isEmpty()) {
    message_index_ = 0;
  }

  const bool accounts_changed = first_load || (accounts_ != prev_accounts);
  const bool labels_changed = first_load || (labels_ != prev_labels);
  const bool messages_changed =
      !same_folder || (messages_ != prev_messages);

  SetStatus(first_error.isEmpty() ? tr("Ready") : first_error);
  SetBusy(false);
  if (accounts_changed) {
    emit accountsChanged();
  }
  if (first_load || account_index_ != old_account_index) {
    emit accountIndexChanged();
  }
  if (labels_changed) {
    emit labelsChanged();
  }
  if (first_load || label_index_ != old_label_index) {
    emit labelIndexChanged();
  }
  if (messages_changed) {
    emit messagesChanged();
  }
  if (first_load || message_index_ != old_message_index) {
    emit messageIndexChanged();
  }
  if (!std::exchange(loaded_, true)) {
    emit loadedChanged();
  }

  // The reader keeps showing the same message's body.
  if (!same_message) {
    LoadSelectedBody();
  }

  qInfo().noquote() << QStringLiteral(
                           "MailController loaded: %1 account(s), %2 label(s), "
                           "%3 message(s)")
                           .arg(accounts_.size())
                           .arg(labels_.size())
                           .arg(messages_.size());
  SelectOpenedMessage();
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
  NotifySelectedMessageChanged();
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
  NotifySelectedMessageChanged();
  emit messageIndexChanged();

  if (!messages_.isEmpty()) {
    setMessageIndex(0);
  }
}

void MailController::NotifySelectedMessageChanged() {
  reader_->SetBody(body_);
  emit selectedMessageChanged();
}

void MailController::LoadSelectedBody() {
  // Stop waiting for the body shown before.
  if (body_cancel_) {
    body_cancel_->store(true);
    body_cancel_.reset();
  }
  body_ = {};
  if (account_index_ < 0 ||
      account_index_ >= static_cast<int>(account_entries_.size()) ||
      message_index_ < 0 || message_index_ >= messages_.size()) {
    NotifySelectedMessageChanged();
    return;
  }

  const QVariantMap message = messages_[message_index_].toMap();
  const QString message_id = message.value(QStringLiteral("id")).toString();
  const models::AccountInfo info = account_entries_[account_index_].info;

  utils::MailsyncHandler mailsync_handler;
  QString error;
  body_ = mailsync_handler.FetchMessageBody(info, message_id, &error);
  if (error.isEmpty() && !body_.body.isEmpty()) {
    NotifySelectedMessageChanged();
    return;
  }

  body_.message_id = message_id;
  body_.subject = message.value(QStringLiteral("subject")).toString();
  body_.from = message.value(QStringLiteral("from")).toString();
  body_.to = message.value(QStringLiteral("to")).toString();
  body_.cc = message.value(QStringLiteral("cc")).toString();
  body_.bcc = message.value(QStringLiteral("bcc")).toString();
  body_.is_plaintext = true;
  FetchBody(info, message_id);
  NotifySelectedMessageChanged();
}

void MailController::FetchBody(const models::AccountInfo& info,
                               const QString& message_id) {
  daemon_.FetchBodies(info.id, {message_id});

  auto cancel = std::make_shared<std::atomic_bool>(false);
  body_cancel_ = cancel;
  auto* watcher = new QFutureWatcher<utils::MailsyncBody>(this);
  connect(watcher, &QFutureWatcher<utils::MailsyncBody>::finished, this,
          [this, watcher, cancel, account_id = info.id]() {
            watcher->deleteLater();
            if (cancel->load()) {
              return;
            }
            body_cancel_.reset();
            utils::MailsyncBody body = watcher->result();
            if (body.body.isEmpty()) {
              // What keeps the account from syncing says more.
              QString error = tr("timed out fetching the message body");
              for (const AccountEntry& entry : account_entries_) {
                if (entry.info.id == account_id && !entry.sync_error.isEmpty()) {
                  error = entry.sync_error;
                }
              }
              body_.body = error;
              body_.is_plaintext = true;
            } else {
              body_ = std::move(body);
            }
            NotifySelectedMessageChanged();
          });
  body_future_ = QtConcurrent::run([info, message_id, cancel, quit = cancel_]() {
    QElapsedTimer timer;
    timer.start();
    utils::MailsyncHandler handler;
    while (!cancel->load() && !quit->load() &&
           timer.elapsed() < kBodyTimeoutMs) {
      QString error;
      utils::MailsyncBody body =
          handler.FetchMessageBody(info, message_id, &error);
      if (!body.body.isEmpty()) {
        return body;
      }
      QThread::msleep(300);
    }
    return utils::MailsyncBody{};
  });
  watcher->setFuture(body_future_);
}

QVariantMap MailController::respond(const QString& kind) {
  if (!canRespond() || message_index_ >= messages_.size() ||
      account_index_ < 0 ||
      account_index_ >= static_cast<int>(account_entries_.size())) {
    return {};
  }
  const bool forward = kind == QStringLiteral("forward");
  const models::AccountInfo& info = account_entries_[account_index_].info;
  // Read again: body_ holds an error where the body could not be fetched.
  QString error;
  const utils::MailsyncBody original = utils::MailsyncHandler().FetchMessageBody(
      info,
      messages_[message_index_].toMap().value(QStringLiteral("id")).toString(),
      &error);
  if (original.body.isEmpty() && (forward || original.from_addresses.empty())) {
    qWarning().noquote() << "Could not answer the message:" << error;
    emit changeFailed(forward ? tr("Could not forward the message")
                              : tr("Could not reply to the message"),
                      tr("It has not been downloaded yet."));
    return {};
  }

  QVariantMap draft = utils::BuildResponse(
      original,
      forward                              ? utils::ResponseKind::kForward
      : kind == QStringLiteral("replyAll") ? utils::ResponseKind::kReplyAll
                                           : utils::ResponseKind::kReply,
      info.email);
  draft.insert(QStringLiteral("accountIndex"), account_index_);
  QVariantList files;
  for (const QString& path :
       draft.value(QStringLiteral("attachments")).toStringList()) {
    files.append(QUrl::fromLocalFile(path));
  }
  draft.insert(QStringLiteral("attachments"), files);
  const QString quote = draft.value(QStringLiteral("quoteHtml")).toString();
  if (!quote.isEmpty()) {
    utils::MailsyncBody page;
    page.body = utils::QuotePage(quote);
    page.inline_images = original.inline_images;
    draft.insert(QStringLiteral("quoteUrl"), reader_->AddPage(page));
  }
  return draft;
}

void MailController::releaseQuote(const QUrl& url) {
  // Not the page of the message shown.
  if (url != reader_->url()) {
    reader_->RemovePage(url);
  }
}

QString MailController::send(int account_index, const QVariantMap& message) {
  if (account_index < 0 ||
      account_index >= static_cast<int>(account_entries_.size())) {
    return {};
  }
  QJsonObject json;
  for (const char* key : {"to", "cc", "bcc"}) {
    json.insert(QString::fromLatin1(key),
                QJsonArray::fromVariantList(
                    message.value(QString::fromLatin1(key)).toList()));
  }
  json.insert(QStringLiteral("subject"),
              message.value(QStringLiteral("subject")).toString());
  json.insert(
      QStringLiteral("html"),
      utils::AppendQuote(message.value(QStringLiteral("html")).toString(),
                         message.value(QStringLiteral("quoteHtml")).toString()));
  json.insert(QStringLiteral("inlineImages"),
              QJsonArray::fromVariantList(
                  message.value(QStringLiteral("inlineImages")).toList()));
  for (const char* key : {"replyToMessageId", "forwardedMessageId"}) {
    json.insert(QString::fromLatin1(key),
                message.value(QString::fromLatin1(key)).toString());
  }
  QJsonArray attachments;
  for (const QVariant& path :
       message.value(QStringLiteral("attachments")).toList()) {
    attachments.append(path.toString());
  }
  json.insert(QStringLiteral("attachments"), attachments);

  const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
  sends_.insert(id);
  emit sendingChanged();
  daemon_.Send(id, account_entries_[account_index].info.id, json);
  return id;
}

void MailController::FinishSend(const QString& id, bool sent,
                                const QString& error) {
  // Sent from another window, or before this one started.
  if (!sends_.remove(id)) {
    return;
  }
  qInfo().noquote() << (sent ? QStringLiteral("Sent message %1").arg(id)
                             : QStringLiteral("Could not send message %1: %2")
                                   .arg(id, error));
  emit sendFinished(id, sent, error);
  emit sendingChanged();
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

void MailController::cancelSaveAccount(const QString& request_id) {
  const auto save_cancel = save_cancels_.take(request_id);
  if (!save_cancel) {
    return;
  }
  save_cancel->store(true);
  emit accountSaveFinished(request_id, false, tr("Sign-in cancelled."),
                           QString(), QString());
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

  auto save_cancel = std::make_shared<std::atomic_bool>(false);
  save_cancels_.insert(request, save_cancel);
  const bool keeps_password =
      info.imap_password.isEmpty() || info.smtp_password.isEmpty();

  const auto finish_save = [this, request, id = info.id, save_cancel](
                               const AccountSaveResult& result) {
    if (!save_cancels_.remove(request) || save_cancel->load()) {
      return;
    }
    emit accountSaveFinished(request, result.saved, result.error,
                             result.service, id);
    if (result.saved) {
      // The daemon syncs it; it shows, and its mail as it comes.
      daemon_.ReloadAccounts();
      select_account_id_ = id;
      StartLoad();
    }
  };

  const auto with_keyring_for_request =
      [this, request, save_cancel](std::function<void()> then) {
        if (utils::KeyringUnlocker::IsLocked()) {
          emit accountSaveStatus(
              request, tr("Waiting for the keyring to be unlocked…"));
        }
        WithKeyring([save_cancel, then = std::move(then)]() mutable {
          if (!save_cancel->load()) {
            then();
          }
        });
      };

  const auto start_worker = [this, request, info, same_password, keeps_password,
                             save_cancel, finish_save,
                             with_keyring_for_request]() {
    auto* watcher = new QFutureWatcher<AccountSaveResult>(this);
    connect(watcher, &QFutureWatcher<AccountSaveResult>::finished, this,
            [this, watcher, request, info, keeps_password, save_cancel,
             finish_save, with_keyring_for_request]() {
              const AccountSaveResult result = watcher->result();
              watcher->deleteLater();
              if (save_cancel->load() || !save_cancels_.contains(request)) {
                return;
              }
              if (!result.error.isEmpty() || keeps_password) {
                finish_save(result);
                return;
              }
              // New account or full password edit: test succeeded; now store
              // in the keyring and database.
              with_keyring_for_request([this, info, save_cancel, finish_save]() {
                auto* store_watcher = new QFutureWatcher<AccountSaveResult>(this);
                connect(store_watcher,
                        &QFutureWatcher<AccountSaveResult>::finished, this,
                        [store_watcher, finish_save]() {
                          const AccountSaveResult stored =
                              store_watcher->result();
                          store_watcher->deleteLater();
                          finish_save(stored);
                        });
                store_watcher->setFuture(QtConcurrent::run([info]() {
                  static std::mutex store_mutex;
                  const std::lock_guard<std::mutex> lock(store_mutex);
                  AccountSaveResult stored;
                  const utils::LocalAccountStore store;
                  for (const models::AccountInfo& existing :
                       store.Load(false, &stored.error)) {
                    if (existing.id != info.id &&
                        existing.email.compare(info.email,
                                               Qt::CaseInsensitive) == 0) {
                      stored.error =
                          tr("%1 is set up already.").arg(info.email);
                      return stored;
                    }
                  }
                  if (stored.error.isEmpty()) {
                    stored.saved = store.Save(info, &stored.error);
                  }
                  return stored;
                }));
              });
            });
    watcher->setFuture(QtConcurrent::run(
        [info, same_password, keeps_password, save_cancel]() mutable {
          // One at a time, so that the check for the address sees the account
          // another save is adding.
          static std::mutex save_mutex;
          const std::lock_guard<std::mutex> lock(save_mutex);
          AccountSaveResult result;
          if (save_cancel->load()) {
            result.error = tr("Sign-in cancelled.");
            return result;
          }
          const utils::LocalAccountStore store;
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
            } else if (stored.email.compare(info.email, Qt::CaseInsensitive) ==
                       0) {
              result.error = tr("%1 is set up already.").arg(info.email);
              return result;
            }
          }
          if (!result.error.isEmpty()) {
            return result;
          }
          info.password = info.imap_password;

          const utils::MailsyncTestResult test =
              utils::MailsyncHandler().TestAccountBlocking(info, save_cancel);
          if (!test.ok) {
            result.error = test.message;
            result.service = test.service;
            qInfo().noquote() << "Account check failed:" << test.service
                              << test.error;
            return result;
          }
          if (keeps_password) {
            result.saved = store.Save(info, &result.error);
          }
          return result;
        }));
  };

  if (keeps_password) {
    with_keyring_for_request(start_worker);
  } else {
    start_worker();
  }
  return request;
}

QString MailController::removeAccount(const QString& id) {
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
    if (profiles_.profiles.remove(id) > 0) {
      const QString profile_error = SaveProfiles();
      if (!profile_error.isEmpty()) {
        qWarning().noquote() << profile_error;
      }
    }
    // MailSync works on its data until the daemon stops it.
    daemon_.ReloadAccountsAndWait(kReleaseAccountTimeoutMs);
    utils::MailsyncHandler::RemoveAccountData(info);
    StartLoad();
    return {};
  }
  return error.isEmpty() ? tr("This account is not one added in GXDE Mail.")
                         : error;
}

QString MailController::setAccountDisplayName(const QString& id,
                                              const QString& name) {
  const QString trimmed = name.simplified();
  if (profiles_.profiles.value(id).display_name == trimmed) {
    return {};
  }
  profiles_.profiles[id].display_name = trimmed;
  return SaveProfiles();
}

QString MailController::setAccountAvatar(const QString& id, const QUrl& file) {
  if (file.isEmpty()) {
    profiles_.profiles[id].avatar.clear();
    return SaveProfiles();
  }
  QString error;
  if (!profiles_.SetAvatar(id, file.toLocalFile(), &error)) {
    return error;
  }
  return SaveProfiles();
}

QString MailController::SaveProfiles() {
  QString error;
  if (!profiles_.Save(&error)) {
    return error;
  }
  for (int i = 0; i < static_cast<int>(account_entries_.size()); ++i) {
    QVariantMap account = accounts_[i].toMap();
    const QVariantMap shown = AccountToVariant(account_entries_[i].info);
    account.insert(QStringLiteral("displayName"),
                   shown.value(QStringLiteral("displayName")));
    account.insert(QStringLiteral("avatar"), shown.value(QStringLiteral("avatar")));
    account.insert(QStringLiteral("ownAvatar"),
                   shown.value(QStringLiteral("ownAvatar")));
    accounts_[i] = account;
  }
  emit accountsChanged();
  return {};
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
