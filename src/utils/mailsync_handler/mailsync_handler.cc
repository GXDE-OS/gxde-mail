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
 * Runs MailSync and reads the messages it reports.
 */

#include "src/utils/mailsync_handler/mailsync_handler.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QStringList>
#include <algorithm>
#include <memory>

#include "src/utils/goa_account_handler/goa_account_handler.h"
#include "src/utils/mailsync_handler/goa_token_server.h"

namespace gxde {
namespace mail {
namespace utils {
namespace {

constexpr int kDefaultSyncTimeoutMs = 15000;
constexpr int kStartTimeoutMs = 5000;
constexpr int kMigrateTimeoutMs = 30000;
constexpr int kTerminateTimeoutMs = 2000;

/**
 * @brief Maps an @c ImapSecurity value to the string MailSync expects.
 */
QString SecurityName(models::ImapSecurity security) {
  return security == models::ImapSecurity::kSslTls ? QStringLiteral("SSL / TLS")
                                                   : QStringLiteral("STARTTLS");
}

/**
 * @brief Maps an @c SmtpSecurity value to the string MailSync expects.
 */
QString SecurityName(models::SmtpSecurity security) {
  return security == models::SmtpSecurity::kSslTls ? QStringLiteral("SSL / TLS")
                                                   : QStringLiteral("STARTTLS");
}

/**
 * @brief Formats the first address of a MailSync @c from array.
 */
QString FormatFrom(const QJsonArray& from) {
  if (from.isEmpty()) {
    return {};
  }
  const QJsonObject first = from.first().toObject();
  const QString name = first.value(QStringLiteral("name")).toString();
  const QString email = first.value(QStringLiteral("email")).toString();
  if (name.isEmpty()) {
    return email;
  }
  if (email.isEmpty()) {
    return name;
  }
  return QStringLiteral("%1 <%2>").arg(name, email);
}

/**
 * @brief Maps a GOA provider type to the provider name MailSync expects.
 */
QString ProviderName(const QString& provider_type) {
  if (provider_type == QStringLiteral("google")) {
    return QStringLiteral("gmail");
  }
  if (provider_type == QStringLiteral("microsoft") ||
      provider_type == QStringLiteral("office365") ||
      provider_type == QStringLiteral("outlook")) {
    return QStringLiteral("office365");
  }
  return QStringLiteral("imap");
}

/**
 * @brief Builds the account JSON accepted by @c mailsync.
 */
QString BuildAccountJson(const models::AccountInfo& account) {
  QJsonObject settings;
  settings.insert(QStringLiteral("imap_host"), account.imap_addr);
  settings.insert(QStringLiteral("imap_port"), account.imap_port);
  settings.insert(QStringLiteral("imap_username"), account.imap_user_name);
  settings.insert(QStringLiteral("imap_password"), account.password);
  settings.insert(QStringLiteral("imap_security"),
                  SecurityName(account.imap_security));
  settings.insert(QStringLiteral("imap_allow_insecure_ssl"),
                  account.imap_allow_unsafe_ssl);
  settings.insert(QStringLiteral("smtp_host"), account.smtp_addr);
  settings.insert(QStringLiteral("smtp_port"), account.smtp_port);
  settings.insert(QStringLiteral("smtp_username"), account.smtp_user_name);
  settings.insert(QStringLiteral("smtp_password"), account.password);
  settings.insert(QStringLiteral("smtp_security"),
                  SecurityName(account.smtp_security));
  settings.insert(QStringLiteral("smtp_allow_insecure_ssl"),
                  account.smtp_allow_unsafe_ssl);
  settings.insert(QStringLiteral("container_folder"), QString());
  settings.insert(QStringLiteral("create_helper_folders"), false);
  if (account.imap_auth_type == models::AuthType::kOauth2Auth) {
    // These values are ignored by the local token endpoint. They only need to
    // be non-empty so MailSync takes its refresh-token path and asks the
    // endpoint for a fresh GOA token whenever the cached one is near expiry.
    settings.insert(QStringLiteral("refresh_token"), QStringLiteral("goa"));
    settings.insert(QStringLiteral("refresh_client_id"), QStringLiteral("goa"));
    settings.insert(QStringLiteral("external_token_endpoint"), true);
  }

  QJsonObject json;
  json.insert(QStringLiteral("id"), account.id);
  json.insert(QStringLiteral("__cls"), QStringLiteral("Account"));
  json.insert(QStringLiteral("provider"), ProviderName(account.provider_type));
  json.insert(QStringLiteral("emailAddress"), account.email);
  json.insert(QStringLiteral("name"), account.full_name);
  json.insert(QStringLiteral("settings"), settings);
  json.insert(QStringLiteral("aliases"), QJsonArray());
  json.insert(QStringLiteral("label"), account.email);
  return QString::fromUtf8(QJsonDocument(json).toJson(QJsonDocument::Compact));
}

/**
 * @brief Creates the per-account MailSync data directory.
 */
QString PrepareConfigDir(const models::AccountInfo& account) {
  QString base =
      QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  if (base.isEmpty()) {
    base = QDir::tempPath() + QStringLiteral("/gxde-mail");
  }

  QString component = account.id;
  if (component.isEmpty()) {
    component = account.email;
  }
  component.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._-]")),
                    QStringLiteral("_"));

  const QString path = base + QStringLiteral("/mailsync/") + component;
  if (!QDir().mkpath(path)) {
    return {};
  }
  return path;
}

/**
 * @brief Creates a link whose path contains "mailspring", as release builds of
 *        MailSync refuse to run otherwise.
 */
QString PrepareLaunchableBinary(const QString& binary,
                                const QString& config_dir) {
  const QString link_dir = config_dir + QStringLiteral("/mailspring-bin");
  if (!QDir().mkpath(link_dir)) {
    return binary;
  }

  const QString link_path = link_dir + QStringLiteral("/mailsync");
  QFile::remove(link_path);
  if (QFile::link(binary, link_path)) {
    return link_path;
  }
  return binary;
}

/**
 * @brief Reads the MailSync timeout, allowing tests to shorten it.
 */
int SyncTimeoutMs() {
  bool ok = false;
  const int value =
      qEnvironmentVariableIntValue("GXDE_MAILSYNC_TIMEOUT_MS", &ok);
  return ok && value > 0 ? value : kDefaultSyncTimeoutMs;
}

/**
 * @brief Records an error object written to MailSync's stdout.
 */
void CaptureServiceError(const QByteArray& raw_line, QString* service_error) {
  const QByteArray line = raw_line.trimmed();
  if (line.isEmpty() || service_error == nullptr) {
    return;
  }

  const QJsonDocument document = QJsonDocument::fromJson(line);
  if (!document.isObject()) {
    return;
  }
  const QJsonValue value = document.object().value(QStringLiteral("error"));
  if (!value.isUndefined() && !value.isNull()) {
    *service_error = value.toString();
  }
}

/**
 * @brief Reads Inbox messages from the SQLite database MailSync maintains.
 *
 * The delta stream is not sufficient here: a warm database does not re-emit
 * existing messages, and Gmail represents the Inbox as the @c \\Inbox label
 * rather than a folder role.
 */
std::vector<MailsyncMessage> LoadMessagesFromDatabase(const QString& config_dir,
                                                      const QString& account_id,
                                                      QString* error) {
  std::vector<MailsyncMessage> result;
  const QString database_path = config_dir + QStringLiteral("/edgehill.db");
  if (!QFileInfo::exists(database_path)) {
    if (error != nullptr) {
      *error = QStringLiteral("MailSync did not create a database");
    }
    return result;
  }

  const QString connection_name = QStringLiteral("mailsync_%1").arg(account_id);
  {
    QSqlDatabase database =
        QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection_name);
    database.setDatabaseName(database_path);
    if (!database.open()) {
      if (error != nullptr) {
        *error = QStringLiteral("could not open the MailSync database: %1")
                     .arg(database.lastError().text());
      }
    } else {
      QHash<QString, QString> folder_roles;
      QSqlQuery folder_query(database);
      if (folder_query.exec(QStringLiteral("SELECT id, role FROM Folder"))) {
        while (folder_query.next()) {
          folder_roles.insert(folder_query.value(0).toString(),
                              folder_query.value(1).toString());
        }
      }

      QSqlQuery message_query(database);
      if (!message_query.exec(QStringLiteral("SELECT data FROM Message"))) {
        if (error != nullptr) {
          *error = QStringLiteral("could not read messages: %1")
                       .arg(message_query.lastError().text());
        }
      } else {
        while (message_query.next()) {
          const QJsonObject model =
              QJsonDocument::fromJson(message_query.value(0).toByteArray())
                  .object();
          if (model.isEmpty()) {
            continue;
          }

          bool in_inbox = false;
          const QJsonArray labels =
              model.value(QStringLiteral("labels")).toArray();
          for (const QJsonValue& label : labels) {
            if (label.toString().compare(QStringLiteral("\\Inbox"),
                                         Qt::CaseInsensitive) == 0) {
              in_inbox = true;
              break;
            }
          }
          if (!in_inbox) {
            const QJsonObject folders =
                model.value(QStringLiteral("folders")).toObject();
            for (auto it = folders.constBegin(); it != folders.constEnd();
                 ++it) {
              if (folder_roles.value(it.key()) == QStringLiteral("inbox")) {
                in_inbox = true;
                break;
              }
            }
          }
          if (!in_inbox) {
            continue;
          }

          MailsyncMessage message;
          message.id = model.value(QStringLiteral("id")).toString();
          message.subject = model.value(QStringLiteral("subject")).toString();
          message.from =
              FormatFrom(model.value(QStringLiteral("from")).toArray());
          const QJsonValue date = model.value(QStringLiteral("date"));
          message.date = date.isString() ? date.toString().toLongLong()
                                         : static_cast<qint64>(date.toDouble());
          result.push_back(message);
        }
      }
      database.close();
    }
  }
  QSqlDatabase::removeDatabase(connection_name);

  std::sort(result.begin(), result.end(),
            [](const MailsyncMessage& left, const MailsyncMessage& right) {
              return left.date > right.date;
            });
  return result;
}

}  // namespace

QString MailsyncHandler::FindMailsyncBinary() {
  QStringList candidates;
  const QString from_env = qEnvironmentVariable("MAILSYNC_BIN");
  if (!from_env.isEmpty()) {
    candidates.append(from_env);
  }

  const QString from_path =
      QStandardPaths::findExecutable(QStringLiteral("mailsync"));
  if (!from_path.isEmpty()) {
    candidates.append(from_path);
  }

  const QString app_dir = QCoreApplication::applicationDirPath();
  candidates.append(app_dir + QStringLiteral("/mailsync"));
  candidates.append(app_dir +
                    QStringLiteral("/../lib/mailspring_sync/mailsync"));
  candidates.append(QDir::currentPath() +
                    QStringLiteral("/lib/mailspring_sync/mailsync"));

  for (const QString& candidate : candidates) {
    const QFileInfo info(candidate);
    if (info.isFile() && info.isExecutable()) {
      return info.absoluteFilePath();
    }
  }
  return {};
}

std::vector<MailsyncMessage> MailsyncHandler::FetchReceivedMessages(
    const models::AccountInfo& account, QString* error) {
  if (error != nullptr) {
    error->clear();
  }

  const QString binary = FindMailsyncBinary();
  if (binary.isEmpty()) {
    if (error != nullptr) {
      *error = QStringLiteral(
          "mailsync binary not found; build lib/mailspring_sync or set "
          "MAILSYNC_BIN");
    }
    return {};
  }

  if (account.imap_addr.isEmpty() || account.smtp_addr.isEmpty()) {
    if (error != nullptr) {
      *error = QStringLiteral("GOA account has no IMAP or SMTP host");
    }
    return {};
  }

  const QString config_dir = PrepareConfigDir(account);
  if (config_dir.isEmpty()) {
    if (error != nullptr) {
      *error = QStringLiteral("could not create the MailSync data directory");
    }
    return {};
  }
  const QString launchable = PrepareLaunchableBinary(binary, config_dir);

  const QString account_json = BuildAccountJson(account);
  std::unique_ptr<GoaTokenServer> token_server;
  if (account.imap_auth_type == models::AuthType::kOauth2Auth) {
    if (account.account_path.isEmpty()) {
      if (error != nullptr) {
        *error =
            QStringLiteral("GOA account has no D-Bus path for token refresh");
      }
      return {};
    }
    GoaAccountHandler goa_handler;
    const QString account_path = account.account_path;
    token_server = std::make_unique<GoaTokenServer>(
        [goa_handler, account_path](int* expires_in) {
          return goa_handler.FetchOAuth2AccessToken(account_path, expires_in);
        });
    QString server_error;
    if (!token_server->Start(&server_error)) {
      if (error != nullptr) {
        *error = QStringLiteral("could not start the GOA token endpoint: %1")
                     .arg(server_error);
      }
      return {};
    }
  }

  QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
  environment.insert(QStringLiteral("CONFIG_DIR_PATH"), config_dir);
  environment.insert(QStringLiteral("IDENTITY_SERVER"),
                     QStringLiteral("http://127.0.0.1:9/unreachable"));
  if (token_server) {
    environment.insert(QStringLiteral("MAILSYNC_OAUTH_TOKEN_URL"),
                       token_server->url());
  }

  QProcess migrate;
  migrate.setProcessEnvironment(environment);
  migrate.setProcessChannelMode(QProcess::SeparateChannels);
  migrate.start(launchable, QStringList{QStringLiteral("--mode"),
                                        QStringLiteral("migrate")});
  if (!migrate.waitForStarted(kStartTimeoutMs)) {
    if (error != nullptr) {
      *error = QStringLiteral("could not start mailsync: %1")
                   .arg(migrate.errorString());
    }
    return {};
  }
  if (!migrate.waitForFinished(kMigrateTimeoutMs)) {
    migrate.kill();
    migrate.waitForFinished(kTerminateTimeoutMs);
    if (error != nullptr) {
      *error = QStringLiteral("mailsync migrate timed out");
    }
    return {};
  }
  if (migrate.exitStatus() != QProcess::NormalExit || migrate.exitCode() != 0) {
    const QString stderr_text =
        QString::fromUtf8(migrate.readAllStandardError()).trimmed();
    if (error != nullptr) {
      *error = QStringLiteral("mailsync migrate failed: %1")
                   .arg(stderr_text.left(500));
    }
    return {};
  }

  QProcess sync;
  sync.setProcessEnvironment(environment);
  sync.setProcessChannelMode(QProcess::SeparateChannels);
  sync.start(launchable,
             QStringList{QStringLiteral("--mode"), QStringLiteral("sync")});
  if (!sync.waitForStarted(kStartTimeoutMs)) {
    if (error != nullptr) {
      *error = QStringLiteral("could not start mailsync: %1")
                   .arg(sync.errorString());
    }
    return {};
  }

  sync.write(account_json.toUtf8());
  sync.write("\nnull\n");
  if (!sync.waitForBytesWritten(kStartTimeoutMs)) {
    sync.kill();
    sync.waitForFinished(kTerminateTimeoutMs);
    if (error != nullptr) {
      *error = QStringLiteral("could not send the account to mailsync: %1")
                   .arg(sync.errorString());
    }
    return {};
  }

  QString service_error;
  QByteArray buffer;
  QElapsedTimer timer;
  timer.start();
  const int timeout_ms = SyncTimeoutMs();

  while (timer.elapsed() < timeout_ms && sync.state() != QProcess::NotRunning) {
    QCoreApplication::processEvents();
    if (!sync.waitForReadyRead(200)) {
      continue;
    }
    buffer += sync.readAllStandardOutput();
    int newline = -1;
    while ((newline = buffer.indexOf('\n')) >= 0) {
      CaptureServiceError(buffer.left(newline), &service_error);
      buffer.remove(0, newline + 1);
    }
  }
  CaptureServiceError(buffer, &service_error);

  const bool exited_early = sync.state() == QProcess::NotRunning;
  sync.terminate();
  if (!sync.waitForFinished(kTerminateTimeoutMs)) {
    sync.kill();
    sync.waitForFinished(kTerminateTimeoutMs);
  }

  QString database_error;
  std::vector<MailsyncMessage> messages =
      LoadMessagesFromDatabase(config_dir, account.id, &database_error);
  if (!messages.empty()) {
    return messages;
  }
  if (!service_error.isEmpty()) {
    if (error != nullptr) {
      *error = QStringLiteral("mailsync: %1").arg(service_error);
    }
    return {};
  }
  if (!database_error.isEmpty()) {
    if (error != nullptr) {
      *error = database_error;
    }
    return {};
  }
  if (exited_early) {
    const QString stderr_text =
        QString::fromUtf8(sync.readAllStandardError()).trimmed();
    if (error != nullptr) {
      *error = QStringLiteral("mailsync exited before syncing: %1")
                   .arg(stderr_text.left(500));
    }
  }
  return {};
}

}  // namespace utils
}  // namespace mail
}  // namespace gxde
