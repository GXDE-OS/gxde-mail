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
 * Keeps one account in sync.
 */

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonValue>
#include <QProcessEnvironment>
#include <QUuid>
#include <QSqlDatabase>
#include <QSqlQuery>

#include <algorithm>

#include <signal.h>
#include <sys/prctl.h>

#include "src/utils/goa_account_handler/goa_account_handler.h"
#include "src/mail_daemon/account_sync/account_sync.h"

namespace gxde {
namespace mail {
namespace daemon {
namespace {

constexpr int kFirstRestartDelayMs = 10 * 1000;
constexpr int kLongestRestartDelayMs = 30 * 60 * 1000;
// MailSync that ran this long is thought healthy; the next stop restarts it
// soon again.
constexpr qint64 kHealthyRunMs = 5 * 60 * 1000;
constexpr int kMigrateTimeoutMs = 2 * 60 * 1000;
constexpr int kTerminateTimeoutMs = 2000;
// Large attachments over a slow link take a while.
constexpr qint64 kSendTimeoutMs = 10 * 60 * 1000;
// How long a failed send waits for MailSync to record that it was called off.
constexpr qint64 kCancelTimeoutMs = 30 * 1000;
// Messages dated this long before the newest one in the database still count
// as new, for mail that took a while to arrive.
constexpr qint64 kLateMailSeconds = 24 * 60 * 60;
constexpr int kStderrTailBytes = 2000;

bool IsInboxLabel(const QJsonValue& label) {
  return label.toString().compare(QStringLiteral("\\Inbox"),
                                  Qt::CaseInsensitive) == 0;
}

}  // namespace

AccountSync::AccountSync(const models::AccountInfo& account, QObject* parent)
    : QObject(parent),
      account_(account),
      restart_delay_ms_(kFirstRestartDelayMs) {
  restart_timer_.setSingleShot(true);
  connect(&restart_timer_, &QTimer::timeout, this, &AccountSync::StartMigrate);
  migrate_timer_.setSingleShot(true);
  migrate_timer_.setInterval(kMigrateTimeoutMs);
  connect(&migrate_timer_, &QTimer::timeout, this, [this]() {
    if (state_ == State::kMigrating && process_ != nullptr) {
      process_->kill();
    }
  });
  send_timer_.setInterval(5000);
  connect(&send_timer_, &QTimer::timeout, this, &AccountSync::CheckSends);
}

AccountSync::~AccountSync() { Stop(); }

const models::AccountInfo& AccountSync::account() const { return account_; }

QString AccountSync::error() const { return error_; }

bool AccountSync::sending() const {
  return !tasks_.isEmpty() ||
         std::any_of(sends_.cbegin(), sends_.cend(),
                     [](const PendingSend& send) { return !send.reported; });
}

void AccountSync::Start() {
  if (state_ != State::kStopped) {
    return;
  }
  const QString credentials_error =
      utils::MailsyncHandler::CredentialsError(account_);
  if (!credentials_error.isEmpty()) {
    SetError(credentials_error);
    return;
  }
  const QString binary = utils::MailsyncHandler::FindMailsyncBinary();
  if (binary.isEmpty()) {
    SetError(tr("mailsync binary not found; build lib/mailspring_sync or set "
                "MAILSYNC_BIN"));
    return;
  }
  config_dir_ = utils::MailsyncHandler::DataDirectory(account_);
  if (config_dir_.isEmpty()) {
    SetError(tr("could not create the MailSync data directory"));
    return;
  }
  program_ = utils::MailsyncHandler::LaunchableBinary(binary, config_dir_);

  if (account_.imap_auth_type == models::AuthType::kOauth2Auth) {
    const QString account_path = account_.account_path;
    token_server_ = std::make_unique<utils::GoaTokenServer>(
        [account_path](int* expires_in) {
          return utils::GoaAccountHandler().FetchOAuth2AccessToken(
              account_path, expires_in);
        });
    QString server_error;
    if (!token_server_->Start(&server_error)) {
      token_server_.reset();
      SetError(tr("could not start the GOA token endpoint: %1")
                   .arg(server_error));
      return;
    }
  }
  StartMigrate();
}

void AccountSync::Stop() {
  restart_timer_.stop();
  migrate_timer_.stop();
  send_timer_.stop();
  if (process_ != nullptr) {
    QProcess* process = std::exchange(process_, nullptr);
    process->disconnect(this);
    process->closeWriteChannel();
    process->terminate();
    if (!process->waitForFinished(kTerminateTimeoutMs)) {
      process->kill();
      process->waitForFinished(kTerminateTimeoutMs);
    }
    delete process;
  }
  state_ = State::kStopped;
  queued_.clear();
  buffer_.clear();
  AbandonSends();
  token_server_.reset();
}

void AccountSync::Wake() {
  if (state_ == State::kWaiting) {
    restart_timer_.stop();
    StartMigrate();
    return;
  }
  QJsonObject packet;
  packet.insert(QStringLiteral("type"), QStringLiteral("wake-workers"));
  if (state_ == State::kSyncing) {
    Write(packet);
  }
}

void AccountSync::FetchBodies(const QStringList& ids) {
  if (ids.isEmpty() || state_ == State::kStopped) {
    return;
  }
  QJsonObject packet;
  packet.insert(QStringLiteral("type"), QStringLiteral("need-bodies"));
  packet.insert(QStringLiteral("ids"), QJsonArray::fromStringList(ids));
  Write(packet);
}

void AccountSync::Send(const QString& request_id,
                       const utils::MailsyncOutgoing& message) {
  const auto fail = [this, request_id](const QString& error) {
    // After the caller is done with this call.
    QTimer::singleShot(0, this, [this, request_id, error]() {
      emit sendFinished(request_id, false, error);
    });
  };
  if (state_ == State::kStopped) {
    fail(error_.isEmpty() ? tr("mailsync stopped before sending the message")
                          : error_);
    return;
  }
  // MailSync looks up the Sent folder in it.
  if (!QFileInfo::exists(config_dir_ + QStringLiteral("/edgehill.db"))) {
    fail(tr("MailSync database not found; sync first"));
    return;
  }
  // MailSync only retries quietly when GOA has no token for it, e.g. while
  // the keyring is locked; find that out first.
  if (account_.imap_auth_type == models::AuthType::kOauth2Auth &&
      utils::GoaAccountHandler()
          .FetchOAuth2AccessToken(account_.account_path, nullptr)
          .isEmpty()) {
    fail(tr("GNOME Online Accounts could not sign in to the account; unlock "
            "the keyring, or sign in again in the Online Accounts settings"));
    return;
  }

  PendingSend send;
  send.request_id = request_id;
  QString error;
  const QJsonObject task = utils::MailsyncHandler::BuildSendTask(
      account_, message, config_dir_, &send.staged_dirs, &error);
  if (task.isEmpty()) {
    fail(error);
    return;
  }
  send.started.start();
  const QString task_id = task.value(QStringLiteral("id")).toString();
  sends_.insert(task_id, send);
  send_timer_.start();

  QJsonObject packet;
  packet.insert(QStringLiteral("type"), QStringLiteral("queue-task"));
  packet.insert(QStringLiteral("task"), task);
  Write(packet);
  // Workers that could not reach the server sleep for minutes, and MailSync
  // never reached it has none to send with; try now, so that the send fails
  // at once if the server is still out of reach.
  if (!error_.isEmpty()) {
    Wake();
  }
}

void AccountSync::QueueTask(const QString& request_id, QJsonObject task) {
  const auto fail = [this, request_id](const QString& error) {
    // After the caller is done with this call.
    QTimer::singleShot(0, this, [this, request_id, error]() {
      emit taskFinished(request_id, false, error);
    });
  };
  static const QStringList kTasks{
      QStringLiteral("ChangeLabelsTask"), QStringLiteral("ChangeFolderTask"),
      QStringLiteral("SyncbackCategoryTask"),
      QStringLiteral("DestroyCategoryTask")};
  if (!kTasks.contains(task.value(QStringLiteral("__cls")).toString())) {
    fail(tr("GXDE Mail does not know this change"));
    return;
  }
  if (state_ == State::kStopped) {
    fail(error_.isEmpty() ? tr("mailsync is not running") : error_);
    return;
  }

  const QString task_id = QStringLiteral("gxde-task-") +
                          QUuid::createUuid().toString(QUuid::Id128);
  task.insert(QStringLiteral("id"), task_id);
  task.insert(QStringLiteral("aid"), account_.id);
  task.insert(QStringLiteral("status"), QStringLiteral("local"));
  tasks_.insert(task_id, request_id);

  QJsonObject packet;
  packet.insert(QStringLiteral("type"), QStringLiteral("queue-task"));
  packet.insert(QStringLiteral("task"), task);
  Write(packet);
}

QProcess* AccountSync::NewProcess() {
  auto* process = new QProcess(this);
  QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
  environment.insert(QStringLiteral("CONFIG_DIR_PATH"), config_dir_);
  environment.insert(QStringLiteral("IDENTITY_SERVER"),
                     QStringLiteral("http://127.0.0.1:9/unreachable"));
  // Tells when a worker could not reach the server, which fails a send.
  environment.insert(QStringLiteral("WORKER_STATE_EVENTS"), QStringLiteral("1"));
  if (token_server_) {
    environment.insert(QStringLiteral("MAILSYNC_OAUTH_TOKEN_URL"),
                       token_server_->url());
  }
  process->setProcessEnvironment(environment);
  process->setProcessChannelMode(QProcess::SeparateChannels);
  // MailSync goes with the daemon, however the daemon ends.
  process->setChildProcessModifier([]() { prctl(PR_SET_PDEATHSIG, SIGTERM); });
  connect(process, &QProcess::finished, this, &AccountSync::OnFinished);
  connect(process, &QProcess::errorOccurred, this,
          [this, process](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart && process == process_) {
              SetError(tr("could not start mailsync: %1")
                           .arg(process->errorString()));
              process_ = nullptr;
              process->deleteLater();
              ScheduleRestart();
            }
          });
  connect(process, &QProcess::readyReadStandardError, this, [this, process]() {
    stderr_tail_ += process->readAllStandardError();
    if (stderr_tail_.size() > kStderrTailBytes) {
      stderr_tail_ = stderr_tail_.right(kStderrTailBytes);
    }
  });
  return process;
}

void AccountSync::StartMigrate() {
  state_ = State::kMigrating;
  stderr_tail_.clear();
  process_ = NewProcess();
  migrate_timer_.start();
  process_->start(program_,
                  {QStringLiteral("--mode"), QStringLiteral("migrate")});
}

void AccountSync::StartSync() {
  state_ = State::kSyncing;
  stderr_tail_.clear();
  buffer_.clear();
  ReadDatabase();
  process_ = NewProcess();
  connect(process_, &QProcess::readyReadStandardOutput, this,
          &AccountSync::OnStandardOutput);
  process_->start(program_, {QStringLiteral("--mode"), QStringLiteral("sync")});
  running_.start();
  process_->write(utils::MailsyncHandler::AccountJson(account_).toUtf8());
  process_->write("\nnull\n");
  for (const QByteArray& packet : std::exchange(queued_, {})) {
    process_->write(packet);
  }
  qInfo().noquote() << "Syncing" << account_.id;
}

void AccountSync::OnFinished(int exit_code, QProcess::ExitStatus status) {
  QProcess* process = std::exchange(process_, nullptr);
  if (process == nullptr) {
    return;
  }
  process->deleteLater();
  const QString output = QString::fromUtf8(stderr_tail_).trimmed();

  if (state_ == State::kMigrating) {
    migrate_timer_.stop();
    if (status == QProcess::NormalExit && exit_code == 0) {
      StartSync();
      return;
    }
    SetError(tr("mailsync migrate failed: %1").arg(output.right(500)));
    ScheduleRestart();
    return;
  }

  // What it said last, in its output, is likelier to say why.
  OnStandardOutput();
  qWarning().noquote() << "MailSync stopped for" << account_.id << "with"
                       << exit_code << output.right(500);
  if (error_.isEmpty()) {
    SetError(tr("mailsync exited before syncing: %1").arg(output.right(500)));
  }
  AbandonSends();
  if (running_.elapsed() >= kHealthyRunMs) {
    restart_delay_ms_ = kFirstRestartDelayMs;
  }
  ScheduleRestart();
}

void AccountSync::ScheduleRestart() {
  state_ = State::kWaiting;
  queued_.clear();
  restart_timer_.start(restart_delay_ms_);
  restart_delay_ms_ = std::min(restart_delay_ms_ * 2, kLongestRestartDelayMs);
}

void AccountSync::OnStandardOutput() {
  if (process_ == nullptr) {
    return;
  }
  buffer_ += process_->readAllStandardOutput();
  int newline = -1;
  while ((newline = buffer_.indexOf('\n')) >= 0) {
    const QByteArray line = buffer_.left(newline).trimmed();
    buffer_.remove(0, newline + 1);
    if (!line.isEmpty()) {
      HandleLine(line);
    }
  }
}

void AccountSync::HandleLine(const QByteArray& line) {
  const QJsonObject object = QJsonDocument::fromJson(line).object();
  if (object.isEmpty()) {
    return;
  }
  const QString type = object.value(QStringLiteral("type")).toString();
  const QString model_class =
      object.value(QStringLiteral("modelClass")).toString();
  const QJsonArray models = object.value(QStringLiteral("modelJSONs")).toArray();

  if (type == QStringLiteral("persist")) {
    if (model_class == QStringLiteral("Task")) {
      HandleTasks(models);
    } else if (model_class == QStringLiteral("Message")) {
      HandleMessages(models);
      emit mailChanged();
    } else if (model_class == QStringLiteral("Folder") ||
               model_class == QStringLiteral("Label")) {
      HandleFolders(models);
      emit mailChanged();
    } else if (model_class == QStringLiteral("Thread")) {
      emit mailChanged();
    } else if (model_class == QStringLiteral("ProcessState")) {
      for (const QJsonValue& value : models) {
        if (value.toObject().value(QStringLiteral("connectionError")).toBool()) {
          SetError(utils::MailsyncHandler::DescribeSyncError(
              QStringLiteral("imap"), QStringLiteral("ErrorConnection")));
        } else {
          SetError({});
        }
      }
    }
  } else if (type == QStringLiteral("unpersist")) {
    if (model_class == QStringLiteral("Message") ||
        model_class == QStringLiteral("Thread") ||
        model_class == QStringLiteral("Folder") ||
        model_class == QStringLiteral("Label")) {
      emit mailChanged();
    }
  } else if (type == QStringLiteral("worker-state") &&
             object.value(QStringLiteral("state")).toString() ==
                 QStringLiteral("sleeping")) {
    if (object.value(QStringLiteral("error")).toBool()) {
      // A worker could not reach or sign in to the server, and waits minutes
      // before trying again; a send would wait as long.
      FailUnsent(tr("could not connect to the mail server"));
    } else if (object.value(QStringLiteral("worker")).toString() ==
               QStringLiteral("background")) {
      // A full pass went through.
      SetError({});
      restart_delay_ms_ = kFirstRestartDelayMs;
    }
  }

  const QJsonValue error = object.value(QStringLiteral("error"));
  if (error.isString() && !error.toString().isEmpty()) {
    SetError(utils::MailsyncHandler::DescribeSyncError(
        object.value(QStringLiteral("error_service")).toString(),
        error.toString()));
  }
}

void AccountSync::HandleTasks(const QJsonArray& models) {
  for (const QJsonValue& value : models) {
    const QJsonObject model = value.toObject();
    const QString task_id = model.value(QStringLiteral("id")).toString();
    const QString status = model.value(QStringLiteral("status")).toString();
    if (tasks_.contains(task_id)) {
      if (status == QStringLiteral("complete") ||
          status == QStringLiteral("cancelled")) {
        const QString request_id = tasks_.take(task_id);
        const QJsonObject task_error =
            model.value(QStringLiteral("error")).toObject();
        if (status == QStringLiteral("cancelled")) {
          emit taskFinished(request_id, false, tr("the change was cancelled"));
        } else if (task_error.isEmpty()) {
          emit taskFinished(request_id, true, {});
          // A folder or label made, renamed or deleted shows, or goes, once
          // the folders are listed again.
          const QString task_class = model.value(QStringLiteral("__cls")).toString();
          if (task_class == QStringLiteral("SyncbackCategoryTask") ||
              task_class == QStringLiteral("DestroyCategoryTask")) {
            Wake();
          }
        } else {
          emit taskFinished(
              request_id, false,
              utils::MailsyncHandler::DescribeTaskError(task_error));
        }
        // The folders and labels changed on the server too.
        emit mailChanged();
      }
      continue;
    }
    auto it = sends_.find(task_id);
    if (it == sends_.end()) {
      continue;
    }
    it->handed_over = it->handed_over ||
                      model.value(QStringLiteral("_performRemoteRan")).toBool();
    const bool called_off = model.value(QStringLiteral("should_cancel")).toBool();
    if (status == QStringLiteral("complete") ||
        status == QStringLiteral("cancelled")) {
      if (!it->reported) {
        const QJsonObject task_error =
            model.value(QStringLiteral("error")).toObject();
        if (status == QStringLiteral("cancelled")) {
          emit sendFinished(it->request_id, false,
                            tr("sending was cancelled"));
        } else if (task_error.isEmpty()) {
          emit sendFinished(it->request_id, true, {});
        } else {
          emit sendFinished(
              it->request_id, false,
              utils::MailsyncHandler::DescribeTaskError(task_error));
        }
      }
      ForgetSend(task_id);
      // MailSync files the sent message in Sent.
      emit mailChanged();
    } else if (called_off && it->reported) {
      ForgetSend(task_id);
    }
  }
}

bool AccountSync::IsAccountAddress(const QString& email) const {
  return !email.isEmpty() &&
         email.compare(account_.email, Qt::CaseInsensitive) == 0;
}

bool AccountSync::IsAddressedToAccount(const QJsonObject& model) const {
  for (const QString& field :
       {QStringLiteral("to"), QStringLiteral("cc"), QStringLiteral("bcc")}) {
    const QJsonArray recipients = model.value(field).toArray();
    for (const QJsonValue& recipient : recipients) {
      if (IsAccountAddress(
              recipient.toObject().value(QStringLiteral("email")).toString())) {
        return true;
      }
    }
  }
  return false;
}

void AccountSync::HandleMessages(const QJsonArray& models) {
  QList<NewMessage> arrived;
  for (const QJsonValue& value : models) {
    const QJsonObject model = value.toObject();
    const QString id = model.value(QStringLiteral("id")).toString();
    if (id.isEmpty() || known_.contains(id)) {
      continue;
    }
    known_.insert(id);

    const qint64 date = model.value(QStringLiteral("date")).toInteger();
    if (model.value(QStringLiteral("draft")).toBool() ||
        !model.value(QStringLiteral("unread")).toBool() || date < new_since_) {
      continue;
    }

    const QJsonArray labels = model.value(QStringLiteral("labels")).toArray();
    bool in_inbox = std::any_of(labels.begin(), labels.end(), IsInboxLabel);
    const QJsonObject folders = model.value(QStringLiteral("folders")).toObject();
    for (auto it = folders.begin(); !in_inbox && it != folders.end(); ++it) {
      in_inbox = folder_roles_.value(it.key()) == QStringLiteral("inbox");
    }
    if (!in_inbox) {
      continue;
    }

    NewMessage message;
    message.id = id;
    message.date = date;
    message.subject = model.value(QStringLiteral("subject")).toString();
    message.snippet = model.value(QStringLiteral("snippet")).toString();
    const QJsonObject from =
        model.value(QStringLiteral("from")).toArray().at(0).toObject();
    message.from_name = from.value(QStringLiteral("name")).toString();
    message.from_email = from.value(QStringLiteral("email")).toString();
    // What one sent to others, such as a reply that a list sends back, is not
    // news; what one sent to oneself is.
    if (IsAccountAddress(message.from_email) && !IsAddressedToAccount(model)) {
      continue;
    }
    arrived.append(message);
  }
  if (!arrived.isEmpty()) {
    emit messagesArrived(arrived);
  }
}

void AccountSync::HandleFolders(const QJsonArray& models) {
  for (const QJsonValue& value : models) {
    const QJsonObject model = value.toObject();
    folder_roles_.insert(model.value(QStringLiteral("id")).toString(),
                         model.value(QStringLiteral("role")).toString());
  }
}

void AccountSync::FailUnsent(const QString& error) {
  for (const QString& task_id : sends_.keys()) {
    const PendingSend& send = sends_.value(task_id);
    if (!send.reported && !send.handed_over) {
      FailSend(task_id, error);
    }
  }
}

void AccountSync::CheckSends() {
  for (const QString& task_id : sends_.keys()) {
    const PendingSend& send = sends_.value(task_id);
    if (!send.reported && send.started.elapsed() >= kSendTimeoutMs) {
      FailSend(task_id,
               send.handed_over
                   ? tr("it is not known whether the message was sent; look "
                        "in the Sent folder before sending it again")
                   : tr("timed out sending the message"));
    } else if (send.reported && send.started.elapsed() >= kCancelTimeoutMs) {
      ForgetSend(task_id);
    }
  }
  if (sends_.isEmpty()) {
    send_timer_.stop();
  }
}

void AccountSync::FailSend(const QString& task_id, const QString& error) {
  auto it = sends_.find(task_id);
  if (it == sends_.end() || it->reported) {
    return;
  }
  it->reported = true;
  // From now on, the time MailSync gets to call it off.
  it->started.start();
  emit sendFinished(it->request_id, false, error);
  // A task left queued would go out at the next sync, long after the person
  // was told it failed; call it off.
  QJsonObject packet;
  packet.insert(QStringLiteral("type"), QStringLiteral("cancel-task"));
  packet.insert(QStringLiteral("taskId"), task_id);
  Write(packet);
}

void AccountSync::AbandonSends() {
  const QHash<QString, PendingSend> sends = std::exchange(sends_, {});
  send_timer_.stop();
  for (const PendingSend& send : sends) {
    for (const QString& dir : send.staged_dirs) {
      QDir(dir).removeRecursively();
    }
    if (!send.reported) {
      emit sendFinished(
          send.request_id, false,
          send.handed_over
              ? tr("it is not known whether the message was sent; look in the "
                   "Sent folder before sending it again")
              : tr("mailsync stopped before sending the message"));
    }
  }
}

void AccountSync::ForgetSend(const QString& task_id) {
  const PendingSend send = sends_.take(task_id);
  for (const QString& dir : send.staged_dirs) {
    QDir(dir).removeRecursively();
  }
}

void AccountSync::Write(const QJsonObject& packet) {
  const QByteArray line =
      QJsonDocument(packet).toJson(QJsonDocument::Compact) + '\n';
  if (state_ == State::kSyncing && process_ != nullptr) {
    process_->write(line);
  } else {
    queued_.append(line);
  }
}

void AccountSync::SetError(const QString& error) {
  if (error_ == error) {
    return;
  }
  error_ = error;
  if (!error.isEmpty()) {
    qWarning().noquote() << account_.id << error;
  }
  emit errorChanged();
}

void AccountSync::ReadDatabase() {
  known_.clear();
  folder_roles_.clear();
  qint64 newest = 0;
  const QString path = config_dir_ + QStringLiteral("/edgehill.db");
  const QString connection = QStringLiteral("daemon_") + account_.id;
  if (QFileInfo::exists(path)) {
    QSqlDatabase database =
        QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
    database.setDatabaseName(path);
    database.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
    if (database.open()) {
      QSqlQuery query(database);
      if (query.exec(QStringLiteral("SELECT id, date FROM Message"))) {
        while (query.next()) {
          known_.insert(query.value(0).toString());
          newest = std::max(newest, query.value(1).toLongLong());
        }
      }
      if (query.exec(QStringLiteral("SELECT id, role FROM Folder"))) {
        while (query.next()) {
          folder_roles_.insert(query.value(0).toString(),
                               query.value(1).toString());
        }
      }
      database.close();
    }
    database = QSqlDatabase();
    QSqlDatabase::removeDatabase(connection);
  }
  // A new account's first sync brings in all its mail; only what comes after
  // is new.
  new_since_ = known_.isEmpty() ? QDateTime::currentSecsSinceEpoch()
                                : newest - kLateMailSeconds;
}

}  // namespace daemon
}  // namespace mail
}  // namespace gxde
