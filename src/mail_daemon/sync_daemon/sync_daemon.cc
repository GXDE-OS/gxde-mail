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
 * The sync daemon.
 */

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDebug>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSet>
#include <QtConcurrent/QtConcurrent>

#include <iterator>
#include <utility>

#include "src/mail_daemon/sync_daemon/sync_daemon.h"
#include "src/utils/background_sync/background_sync.h"
#include "src/utils/goa_account_handler/goa_account_handler.h"
#include "src/utils/local_account_store/local_account_store.h"
#include "src/utils/mailsync_handler/mailsync_handler.h"

namespace gxde {
namespace mail {
namespace daemon {
namespace {

const char kGoaService[] = "org.gnome.OnlineAccounts";
const char kGoaPath[] = "/org/gnome/OnlineAccounts";
const char kGoaMailInterface[] = "org.gnome.OnlineAccounts.Mail";
const char kObjectManager[] = "org.freedesktop.DBus.ObjectManager";

const char kNotificationsService[] = "org.freedesktop.Notifications";
const char kNotificationsPath[] = "/org/freedesktop/Notifications";
const char kNotificationsInterface[] = "org.freedesktop.Notifications";

// NetworkManager's NM_STATE_CONNECTED_GLOBAL.
constexpr uint kNetworkConnected = 70;
// Messages that came in together are told of one by one up to this many.
constexpr int kMostSingleNotifications = 3;
constexpr int kSnippetLength = 140;

std::vector<utils::MailsyncAddress> AddressesFromJson(const QJsonValue& value) {
  std::vector<utils::MailsyncAddress> addresses;
  for (const QJsonValue& item : value.toArray()) {
    const QJsonObject contact = item.toObject();
    utils::MailsyncAddress address{
        contact.value(QStringLiteral("name")).toString().trimmed(),
        contact.value(QStringLiteral("email")).toString().trimmed()};
    if (!address.email.isEmpty()) {
      addresses.push_back(std::move(address));
    }
  }
  return addresses;
}

QString Sender(const NewMessage& message) {
  return message.from_name.isEmpty() ? message.from_email : message.from_name;
}

}  // namespace

SyncDaemon::SyncDaemon(QObject* parent) : QObject(parent) {
  online_accounts_timer_.setSingleShot(true);
  online_accounts_timer_.setInterval(800);
  connect(&online_accounts_timer_, &QTimer::timeout, this,
          &SyncDaemon::StartReload);
  notify_timer_.setSingleShot(true);
  notify_timer_.setInterval(2000);
  connect(&notify_timer_, &QTimer::timeout, this,
          &SyncDaemon::ShowNotifications);
  quit_timer_.setSingleShot(true);
  connect(&quit_timer_, &QTimer::timeout, this, &SyncDaemon::QuitIfUnneeded);
}

SyncDaemon::~SyncDaemon() {
  // Stopping MailSync tells of the sends it gave up; nobody listens now.
  for (auto& [id, sync] : accounts_) {
    sync->disconnect(this);
  }
  accounts_.clear();
}

bool SyncDaemon::Start(QString* error) {
  QDBusConnection bus = QDBusConnection::sessionBus();
  if (!bus.isConnected()) {
    *error = QStringLiteral("no session bus: %1").arg(bus.lastError().message());
    return false;
  }
  if (!bus.registerObject(QString::fromLatin1(utils::kDaemonPath), this,
                          QDBusConnection::ExportScriptableSlots |
                              QDBusConnection::ExportScriptableSignals)) {
    *error = QStringLiteral("could not register the daemon object");
    return false;
  }
  if (!bus.registerService(QString::fromLatin1(utils::kDaemonService))) {
    *error = QStringLiteral("another daemon runs: %1")
                 .arg(bus.lastError().message());
    return false;
  }

  // An account added, removed, or with its mail turned on or off.
  for (const char* name : {"InterfacesAdded", "InterfacesRemoved"}) {
    bus.connect(QString::fromLatin1(kGoaService), QString::fromLatin1(kGoaPath),
                QString::fromLatin1(kObjectManager), QString::fromLatin1(name),
                this, SLOT(OnOnlineAccountsChanged(QDBusMessage)));
  }
  bus.connect(QString::fromLatin1(kNotificationsService),
              QString::fromLatin1(kNotificationsPath),
              QString::fromLatin1(kNotificationsInterface),
              QStringLiteral("ActionInvoked"), this,
              SLOT(OnNotificationAction(uint, QString)));
  bus.connect(QString::fromLatin1(kNotificationsService),
              QString::fromLatin1(kNotificationsPath),
              QString::fromLatin1(kNotificationsInterface),
              QStringLiteral("ActivationToken"), this,
              SLOT(OnActivationToken(uint, QString)));
  bus.connect(QString::fromLatin1(kNotificationsService),
              QString::fromLatin1(kNotificationsPath),
              QString::fromLatin1(kNotificationsInterface),
              QStringLiteral("NotificationClosed"), this,
              SLOT(OnNotificationClosed(uint, uint)));

  // The servers do not tell of mail that came while the computer slept or
  // was offline.
  QDBusConnection system_bus = QDBusConnection::systemBus();
  system_bus.connect(QStringLiteral("org.freedesktop.login1"),
                     QStringLiteral("/org/freedesktop/login1"),
                     QStringLiteral("org.freedesktop.login1.Manager"),
                     QStringLiteral("PrepareForSleep"), this,
                     SLOT(OnPrepareForSleep(bool)));
  system_bus.connect(QStringLiteral("org.freedesktop.NetworkManager"),
                     QStringLiteral("/org/freedesktop/NetworkManager"),
                     QStringLiteral("org.freedesktop.NetworkManager"),
                     QStringLiteral("StateChanged"), this,
                     SLOT(OnNetworkStateChanged(uint)));

  app_watcher_.setConnection(bus);
  app_watcher_.addWatchedService(QString::fromLatin1(utils::kAppService));
  app_watcher_.setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
  connect(&app_watcher_, &QDBusServiceWatcher::serviceUnregistered, this,
          &SyncDaemon::QuitIfUnneeded);
  // The mail window that started it may not be on the bus yet.
  quit_timer_.start(10 * 1000);

  StartReload();
  return true;
}

void SyncDaemon::Refresh() {
  for (auto& [id, sync] : accounts_) {
    sync->Wake();
  }
  // An account that lacked its password, e.g. with the keyring locked, may
  // have it now.
  StartReload();
}

void SyncDaemon::ReloadAccounts() {
  if (calledFromDBus()) {
    setDelayedReply(true);
    (reloading_ ? next_replies_ : reload_replies_).append(message());
  }
  StartReload();
}

void SyncDaemon::FetchBodies(const QString& account_id,
                             const QStringList& ids) {
  const auto it = accounts_.find(account_id);
  if (it != accounts_.end()) {
    it->second->FetchBodies(ids);
  }
}

void SyncDaemon::Send(const QString& request_id, const QString& account_id,
                      const QString& message_json) {
  const auto it = accounts_.find(account_id);
  if (it == accounts_.end()) {
    QTimer::singleShot(0, this, [this, request_id]() {
      emit SendFinished(request_id, false,
                        tr("This account is not set up in GXDE Mail."));
    });
    return;
  }
  const QJsonObject json = QJsonDocument::fromJson(message_json.toUtf8()).object();
  utils::MailsyncOutgoing message;
  message.to = AddressesFromJson(json.value(QStringLiteral("to")));
  message.cc = AddressesFromJson(json.value(QStringLiteral("cc")));
  message.bcc = AddressesFromJson(json.value(QStringLiteral("bcc")));
  message.subject = json.value(QStringLiteral("subject")).toString();
  message.html = json.value(QStringLiteral("html")).toString();
  for (const QJsonValue& path : json.value(QStringLiteral("attachments")).toArray()) {
    message.attachments.append(path.toString());
  }
  for (const QJsonValue& entry :
       json.value(QStringLiteral("inlineImages")).toArray()) {
    const QJsonObject image = entry.toObject();
    message.inline_images.append(
        {image.value(QStringLiteral("contentId")).toString(),
         image.value(QStringLiteral("path")).toString(),
         image.value(QStringLiteral("mimeType")).toString().toLatin1()});
  }
  message.reply_to_message_id =
      json.value(QStringLiteral("replyToMessageId")).toString();
  message.forwarded_message_id =
      json.value(QStringLiteral("forwardedMessageId")).toString();
  qInfo().noquote() << "Sending" << request_id << "from" << account_id;
  it->second->Send(request_id, message);
}

void SyncDaemon::QueueTask(const QString& request_id,
                           const QString& account_id,
                           const QString& task_json) {
  const auto it = accounts_.find(account_id);
  if (it == accounts_.end()) {
    QTimer::singleShot(0, this, [this, request_id]() {
      emit TaskFinished(request_id, false,
                        tr("This account is not set up in GXDE Mail."));
    });
    return;
  }
  const QJsonObject task = QJsonDocument::fromJson(task_json.toUtf8()).object();
  qInfo().noquote() << "Queueing" << request_id
                    << task.value(QStringLiteral("__cls")).toString() << "for"
                    << account_id;
  it->second->QueueTask(request_id, task);
}

QVariantMap SyncDaemon::Errors() const {
  QVariantMap errors;
  for (const auto& [id, sync] : accounts_) {
    if (!sync->error().isEmpty()) {
      errors.insert(id, sync->error());
    }
  }
  return errors;
}

void SyncDaemon::OnOnlineAccountsChanged(const QDBusMessage& message) {
  const QList<QVariant> arguments = message.arguments();
  if (arguments.size() < 2) {
    return;
  }
  if (message.member() == QStringLiteral("InterfacesAdded")) {
    const auto interfaces =
        qdbus_cast<QMap<QString, QVariantMap>>(arguments.at(1));
    if (!interfaces.contains(QString::fromLatin1(kGoaMailInterface))) {
      return;
    }
  } else if (!arguments.at(1).toStringList().contains(
                 QString::fromLatin1(kGoaMailInterface))) {
    return;
  }
  online_accounts_timer_.start();
}

void SyncDaemon::OnPrepareForSleep(bool sleeping) {
  if (!sleeping) {
    qInfo() << "Woke up; syncing";
    Refresh();
  }
}

void SyncDaemon::OnNetworkStateChanged(uint state) {
  if (state == kNetworkConnected) {
    qInfo() << "Online; syncing";
    for (auto& [id, sync] : accounts_) {
      sync->Wake();
    }
  }
}

void SyncDaemon::StartReload() {
  if (reloading_) {
    reload_again_ = true;
    return;
  }
  reloading_ = true;
  const auto load = [this]() {
    auto* watcher = new QFutureWatcher<std::vector<models::AccountInfo>>(this);
    connect(watcher,
            &QFutureWatcher<std::vector<models::AccountInfo>>::finished, this,
            [this, watcher]() {
              std::vector<models::AccountInfo> infos = watcher->result();
              watcher->deleteLater();
              ApplyAccounts(std::move(infos));
              reloading_ = false;
              for (const QDBusMessage& request :
                   std::exchange(reload_replies_, {})) {
                QDBusConnection::sessionBus().send(request.createReply());
              }
              if (std::exchange(reload_again_, false)) {
                reload_replies_ = std::exchange(next_replies_, {});
                StartReload();
              }
            });
    watcher->setFuture(QtConcurrent::run([]() {
      std::vector<models::AccountInfo> infos =
          utils::GoaAccountHandler().FetchGOAAccounts();
      QString error;
      std::vector<models::AccountInfo> local =
          utils::LocalAccountStore().Load(true, &error);
      if (!error.isEmpty()) {
        qWarning().noquote() << error;
      }
      infos.insert(infos.end(), std::make_move_iterator(local.begin()),
                   std::make_move_iterator(local.end()));
      return infos;
    }));
  };
  // GOA gives passwords and tokens only from an unlocked keyring, and the
  // accounts added in GXDE Mail keep their passwords there too.
  if (utils::KeyringUnlocker::IsLocked()) {
    keyring_unlocker_.EnsureUnlocked([load](bool /*unlocked*/) { load(); });
  } else {
    load();
  }
}

void SyncDaemon::ApplyAccounts(std::vector<models::AccountInfo> infos) {
  bool changed = false;
  QSet<QString> ids;
  for (const models::AccountInfo& info : infos) {
    ids.insert(info.id);
  }
  for (auto it = accounts_.begin(); it != accounts_.end();) {
    if (ids.contains(it->first)) {
      ++it;
      continue;
    }
    qInfo().noquote() << "Account gone:" << it->first;
    fingerprints_.remove(it->first);
    arrived_.remove(it->first);
    delete change_timers_.take(it->first);
    it = accounts_.erase(it);
    changed = true;
  }

  for (const models::AccountInfo& info : infos) {
    if (info.id.isEmpty()) {
      continue;
    }
    // What MailSync is given, and where GOA gives tokens from.
    const QString fingerprint = utils::MailsyncHandler::AccountJson(info) +
                                u'\n' + info.account_path;
    if (accounts_.count(info.id) > 0 &&
        fingerprints_.value(info.id) == fingerprint) {
      continue;
    }
    accounts_.erase(info.id);
    fingerprints_.insert(info.id, fingerprint);
    AddAccount(info);
    changed = true;
  }
  if (changed) {
    emit ErrorsChanged();
  }
}

void SyncDaemon::AddAccount(const models::AccountInfo& info) {
  const QString id = info.id;
  auto sync = std::make_unique<AccountSync>(info);

  QTimer* timer = change_timers_.value(id);
  if (timer == nullptr) {
    timer = new QTimer(this);
    timer->setSingleShot(true);
    timer->setInterval(500);
    connect(timer, &QTimer::timeout, this, [this, id]() { emit MailChanged(id); });
    change_timers_.insert(id, timer);
  }
  connect(sync.get(), &AccountSync::mailChanged, timer,
          [timer]() {
            if (!timer->isActive()) {
              timer->start();
            }
          });
  connect(sync.get(), &AccountSync::errorChanged, this,
          &SyncDaemon::ErrorsChanged);
  connect(sync.get(), &AccountSync::messagesArrived, this,
          [this, id](const QList<NewMessage>& messages) {
            OnMessagesArrived(id, messages);
          });
  connect(sync.get(), &AccountSync::sendFinished, this,
          [this](const QString& request_id, bool sent, const QString& error) {
            qInfo().noquote() << (sent ? QStringLiteral("Sent %1").arg(request_id)
                                       : QStringLiteral("Could not send %1: %2")
                                             .arg(request_id, error));
            emit SendFinished(request_id, sent, error);
            QTimer::singleShot(0, this, &SyncDaemon::QuitIfUnneeded);
          });
  connect(sync.get(), &AccountSync::taskFinished, this,
          [this](const QString& request_id, bool done, const QString& error) {
            if (!done) {
              qInfo().noquote() << "Could not do" << request_id << error;
            }
            emit TaskFinished(request_id, done, error);
            QTimer::singleShot(0, this, &SyncDaemon::QuitIfUnneeded);
          });
  AccountSync* raw = sync.get();
  accounts_[id] = std::move(sync);
  raw->Start();
}

void SyncDaemon::OnMessagesArrived(const QString& account_id,
                                   const QList<NewMessage>& messages) {
  arrived_[account_id].append(messages);
  if (!notify_timer_.isActive()) {
    notify_timer_.start();
  }
}

void SyncDaemon::ShowNotifications() {
  for (auto it = arrived_.cbegin(); it != arrived_.cend(); ++it) {
    const QList<NewMessage>& messages = it.value();
    if (messages.size() <= kMostSingleNotifications) {
      for (const NewMessage& message : messages) {
        QString body = message.subject.toHtmlEscaped();
        const QString snippet = message.snippet.simplified();
        if (!snippet.isEmpty()) {
          body += u'\n' + (snippet.size() > kSnippetLength
                               ? snippet.left(kSnippetLength) + u'…'
                               : snippet)
                              .toHtmlEscaped();
        }
        Notify(it.key(), message.id, Sender(message), body);
      }
      continue;
    }
    QStringList lines;
    for (int i = 0; i < kMostSingleNotifications; ++i) {
      lines.append(tr("%1: %2")
                       .arg(Sender(messages[i]), messages[i].subject)
                       .toHtmlEscaped());
    }
    lines.append(QStringLiteral("…"));
    const auto account = accounts_.find(it.key());
    const QString email =
        account != accounts_.end() ? account->second->account().email : QString();
    Notify(it.key(), QString(),
           tr("%1 new messages for %2").arg(messages.size()).arg(email),
           lines.join(u'\n'));
  }
  arrived_.clear();
}

void SyncDaemon::Notify(const QString& account_id, const QString& message_id,
                        const QString& summary, const QString& body) {
  QDBusMessage call = QDBusMessage::createMethodCall(
      QString::fromLatin1(kNotificationsService),
      QString::fromLatin1(kNotificationsPath),
      QString::fromLatin1(kNotificationsInterface), QStringLiteral("Notify"));
  QVariantMap hints;
  hints.insert(QStringLiteral("desktop-entry"), QStringLiteral("gxde-mail"));
  hints.insert(QStringLiteral("category"), QStringLiteral("email.arrived"));
  call << QCoreApplication::translate("main", "GXDE Mail") << uint(0)
       << QStringLiteral("gxde-mail") << summary << body
       << QStringList{QStringLiteral("default"), tr("Open")} << hints
       << int(-1);
  auto* watcher = new QDBusPendingCallWatcher(
      QDBusConnection::sessionBus().asyncCall(call), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this,
          [this, watcher, account_id, message_id]() {
            const QDBusPendingReply<uint> reply = *watcher;
            watcher->deleteLater();
            if (reply.isError()) {
              qWarning().noquote() << "Could not show a notification:"
                                   << reply.error().message();
              return;
            }
            notifications_.insert(reply.value(), {account_id, message_id});
          });
}

void SyncDaemon::OnActivationToken(uint id, const QString& token) {
  if (notifications_.contains(id)) {
    activation_tokens_.insert(id, token);
  }
}

void SyncDaemon::OnNotificationAction(uint id, const QString& action) {
  // Notifications of other programs come by too.
  if (!notifications_.contains(id)) {
    return;
  }
  const QPair<QString, QString> target = notifications_.value(id);
  if (action == QStringLiteral("default")) {
    OpenMessage(target.first, target.second, activation_tokens_.take(id));
  }
}

void SyncDaemon::OnNotificationClosed(uint id, uint /*reason*/) {
  notifications_.remove(id);
  activation_tokens_.remove(id);
}

void SyncDaemon::OpenMessage(const QString& account_id,
                             const QString& message_id,
                             const QString& activation_token) {
  QDBusConnection bus = QDBusConnection::sessionBus();
  if (bus.interface()->isServiceRegistered(
          QString::fromLatin1(utils::kAppService))) {
    QDBusMessage call = QDBusMessage::createMethodCall(
        QString::fromLatin1(utils::kAppService),
        QString::fromLatin1(utils::kAppPath),
        QString::fromLatin1(utils::kAppInterface), QStringLiteral("OpenMessage"));
    call << account_id << message_id << activation_token;
    bus.asyncCall(call);
    return;
  }
  QProcess process;
  process.setProgram(utils::BackgroundSync::AppProgram());
  process.setArguments(
      {QStringLiteral("--open-message"), account_id, message_id});
  // Lets the window come to the front on Wayland.
  if (!activation_token.isEmpty()) {
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("XDG_ACTIVATION_TOKEN"), activation_token);
    process.setProcessEnvironment(environment);
  }
  if (!process.startDetached()) {
    qWarning().noquote() << "Could not start" << process.program();
  }
}

void SyncDaemon::QuitIfUnneeded() {
  if (utils::BackgroundSync::IsEnabled() ||
      QDBusConnection::sessionBus().interface()->isServiceRegistered(
          QString::fromLatin1(utils::kAppService))) {
    return;
  }
  for (const auto& [id, sync] : accounts_) {
    // It quits once they are sent.
    if (sync->sending()) {
      return;
    }
  }
  qInfo() << "Mail is not received in the background; quitting";
  QCoreApplication::quit();
}

}  // namespace daemon
}  // namespace mail
}  // namespace gxde
