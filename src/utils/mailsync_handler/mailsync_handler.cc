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
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeDatabase>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QStringList>
#include <QTemporaryDir>
#include <QTextDocument>
#include <QThread>
#include <QUuid>
#include <algorithm>
#include <memory>
#include <utility>

#include "goa_token_server/goa_token_server.h"
#include "src/utils/goa_account_handler/goa_account_handler.h"

namespace gxde {
namespace mail {
namespace utils {
namespace {

constexpr int kDefaultSyncTimeoutMs = 15000;
constexpr int kStartTimeoutMs = 5000;
constexpr int kMigrateTimeoutMs = 30000;
constexpr int kTerminateTimeoutMs = 2000;
// Large attachments over a slow link take a while.
constexpr int kSendTimeoutMs = 10 * 60 * 1000;
// How long MailSync gets to record that a send was called off.
constexpr int kCancelTimeoutMs = 3000;
// Signing in to both servers of a new account.
constexpr int kTestTimeoutMs = 90 * 1000;

/**
 * @brief Maps an @c ImapSecurity value to the string MailSync expects.
 */
QString SecurityName(models::ImapSecurity security) {
  switch (security) {
    case models::ImapSecurity::kSslTls:
      return QStringLiteral("SSL / TLS");
    case models::ImapSecurity::kStarttls:
      return QStringLiteral("STARTTLS");
    default:
      // MailSync connects in the clear for any other value.
      return QStringLiteral("none");
  }
}

/**
 * @brief Maps an @c SmtpSecurity value to the string MailSync expects.
 */
QString SecurityName(models::SmtpSecurity security) {
  switch (security) {
    case models::SmtpSecurity::kSslTls:
      return QStringLiteral("SSL / TLS");
    case models::SmtpSecurity::kStarttls:
      return QStringLiteral("STARTTLS");
    default:
      return QStringLiteral("none");
  }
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
 * @brief Builds a @c MailsyncMessage from the JSON stored in the Message table.
 */
MailsyncMessage MessageFromJson(const QJsonObject& model) {
  MailsyncMessage message;
  message.id = model.value(QStringLiteral("id")).toString();
  message.subject = model.value(QStringLiteral("subject")).toString();
  message.from = FormatFrom(model.value(QStringLiteral("from")).toArray());
  const QJsonValue date = model.value(QStringLiteral("date"));
  message.date = date.isString() ? date.toString().toLongLong()
                                 : static_cast<qint64>(date.toDouble());
  return message;
}

/**
 * @brief Maps a label role to the Gmail special-use flag stored on messages.
 */
QString FlagForRole(const QString& role) {
  if (role == QStringLiteral("inbox")) {
    return QStringLiteral("\\Inbox");
  }
  if (role == QStringLiteral("sent")) {
    return QStringLiteral("\\Sent");
  }
  if (role == QStringLiteral("drafts")) {
    return QStringLiteral("\\Draft");
  }
  if (role == QStringLiteral("starred")) {
    return QStringLiteral("\\Starred");
  }
  if (role == QStringLiteral("important")) {
    return QStringLiteral("\\Important");
  }
  if (role == QStringLiteral("trash")) {
    return QStringLiteral("\\Trash");
  }
  if (role == QStringLiteral("spam")) {
    return QStringLiteral("\\Spam");
  }
  if (role == QStringLiteral("all")) {
    return QStringLiteral("\\All");
  }
  return {};
}

/**
 * @brief Creates a prepared query for one page of messages in a label.
 */
QSqlQuery CreateMessagePageQuery(QSqlDatabase& database,
                                 const MailsyncLabel& label, int limit,
                                 int offset) {
  QSqlQuery query(database);
  if (label.source == QStringLiteral("unread")) {
    query.prepare(
        QStringLiteral("SELECT m.data FROM Message m "
                       "WHERE json_extract(m.data, '$.unread') = 1 "
                       "ORDER BY m.date DESC LIMIT ? OFFSET ?"));
    query.addBindValue(limit);
    query.addBindValue(offset);
  } else if (label.source == QStringLiteral("folder")) {
    query.prepare(
        QStringLiteral("SELECT m.data FROM Message m "
                       "JOIN MessageFolder mf ON mf.messageId = m.id "
                       "WHERE mf.folderId = ? "
                       "GROUP BY m.id "
                       "ORDER BY m.date DESC LIMIT ? OFFSET ?"));
    query.addBindValue(label.id);
    query.addBindValue(limit);
    query.addBindValue(offset);
  } else {
    const QString flag = FlagForRole(label.role);
    if (!flag.isEmpty()) {
      query.prepare(
          QStringLiteral("SELECT m.data FROM Message m "
                         "WHERE EXISTS (SELECT 1 FROM "
                         "json_each(json_extract(m.data, '$.labels')) j "
                         "WHERE j.value = ?) "
                         "ORDER BY m.date DESC LIMIT ? OFFSET ?"));
      query.addBindValue(flag);
    } else {
      query.prepare(
          QStringLiteral("SELECT m.data FROM Message m "
                         "JOIN MessageFolder mf ON mf.messageId = m.id "
                         "JOIN json_each(mf.remoteXGMLabels) j "
                         "WHERE j.value = ? "
                         "GROUP BY m.id "
                         "ORDER BY m.date DESC LIMIT ? OFFSET ?"));
      query.addBindValue(label.path);
    }
    query.addBindValue(limit);
    query.addBindValue(offset);
  }
  return query;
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
  // Local accounts may sign in to SMTP with other credentials.
  settings.insert(QStringLiteral("imap_password"),
                  account.imap_password.isEmpty() ? account.password
                                                  : account.imap_password);
  settings.insert(QStringLiteral("imap_security"),
                  SecurityName(account.imap_security));
  settings.insert(QStringLiteral("imap_allow_insecure_ssl"),
                  account.imap_allow_unsafe_ssl);
  settings.insert(QStringLiteral("smtp_host"), account.smtp_addr);
  settings.insert(QStringLiteral("smtp_port"), account.smtp_port);
  settings.insert(QStringLiteral("smtp_username"), account.smtp_user_name);
  settings.insert(QStringLiteral("smtp_password"),
                  account.smtp_password.isEmpty() ? account.password
                                                  : account.smtp_password);
  settings.insert(QStringLiteral("smtp_security"),
                  SecurityName(account.smtp_security));
  settings.insert(QStringLiteral("smtp_allow_insecure_ssl"),
                  account.smtp_allow_unsafe_ssl);
  // Checking the settings signs in to SMTP only; the other way sends a test
  // message.
  settings.insert(QStringLiteral("smtp_verification"), QStringLiteral("login"));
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
 * @brief The per-account MailSync data directory.
 */
QString ConfigDirPath(const models::AccountInfo& account) {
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

  return base + QStringLiteral("/mailsync/") + component;
}

/**
 * @brief Creates the per-account MailSync data directory.
 */
QString PrepareConfigDir(const models::AccountInfo& account) {
  const QString path = ConfigDirPath(account);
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
 * @brief Makes a database connection name unique to the calling thread.
 *
 * The controller reads the database from a worker thread while the GUI thread
 * may read it too; a shared name would make one replace the other.
 */
QString ThreadConnectionName(const QString& base) {
  return QStringLiteral("%1@%2").arg(base).arg(
      reinterpret_cast<quintptr>(QThread::currentThreadId()));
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
 * @brief Tells why a password account has no password.
 */
QString MissingPasswordError(const models::AccountInfo& account) {
  return account.account_provider == models::AccountProvider::kLocal
             ? MailsyncHandler::tr("the password of this account is not in the keyring")
             : MailsyncHandler::tr("GOA did not return a password");
}

/**
 * @brief Writes addresses the way MailSync reads contacts.
 */
QJsonArray AddressesToJson(const std::vector<MailsyncAddress>& addresses) {
  QJsonArray result;
  for (const MailsyncAddress& address : addresses) {
    QJsonObject contact;
    contact.insert(QStringLiteral("email"), address.email);
    // MailSync gives the address a display name whenever one is present.
    if (!address.name.isEmpty()) {
      contact.insert(QStringLiteral("name"), address.name);
    }
    result.append(contact);
  }
  return result;
}

/**
 * @brief Copies a file to attach into MailSync's files directory, where the
 *        send task reads attachments (see MailUtils::pathForFile).
 * @param staged_dir Set to the directory made for the file, to remove later.
 * @return The File model for the draft, or an empty object with @p error set.
 */
QJsonObject StageAttachment(const QString& config_dir, const QString& account_id,
                            const QString& path, QString* staged_dir,
                            QString* error) {
  const QFileInfo info(path);
  if (!info.isFile() || !info.isReadable()) {
    *error = MailsyncHandler::tr("cannot read the attachment “%1”")
                 .arg(info.fileName());
    return {};
  }

  // Lower case hex, as MailSync lower-cases the ID for the directory names.
  const QString id = QUuid::createUuid().toString(QUuid::Id128);
  const QString dir = QStringLiteral("%1/files/%2/%3/%4")
                          .arg(config_dir, id.left(2), id.mid(2, 2), id);
  QString on_disk = info.fileName();
  on_disk.replace(QRegularExpression(QStringLiteral("[\\/:|?*><\"#]")),
                  QStringLiteral("-"));
  if (!QDir().mkpath(dir) || !QFile::copy(path, dir + u'/' + on_disk)) {
    QDir(dir).removeRecursively();
    *error = MailsyncHandler::tr("could not prepare the attachment “%1”")
                 .arg(info.fileName());
    return {};
  }
  *staged_dir = dir;

  QJsonObject file;
  file.insert(QStringLiteral("id"), id);
  file.insert(QStringLiteral("aid"), account_id);
  file.insert(QStringLiteral("__cls"), QStringLiteral("File"));
  file.insert(QStringLiteral("v"), 0);
  file.insert(QStringLiteral("filename"), info.fileName());
  file.insert(QStringLiteral("localFilename"), on_disk);
  file.insert(QStringLiteral("size"), info.size());
  file.insert(QStringLiteral("contentType"),
              QMimeDatabase().mimeTypeForFile(info).name());
  return file;
}

/**
 * @brief Describes the error MailSync recorded on a failed send task.
 */
QString TaskErrorText(const QJsonObject& error) {
  const QString info = error.value(QStringLiteral("debuginfo")).toString();
  const QString key = error.value(QStringLiteral("key")).toString();
  // The keys and mailcore error names performRemoteSendDraft reports.
  if (key == QStringLiteral("send-failed")) {
    if (info == QStringLiteral("ErrorAuthentication")) {
      return MailsyncHandler::tr("the mail server did not accept the sign-in");
    }
    if (info == QStringLiteral("ErrorConnection") ||
        info == QStringLiteral("ErrorTLSNotAvailable") ||
        info == QStringLiteral("ErrorCertificate")) {
      return MailsyncHandler::tr("could not connect to the mail server");
    }
    if (info.startsWith(QStringLiteral("Error"))) {
      return MailsyncHandler::tr("the mail server refused the message (%1)")
          .arg(info);
    }
  } else if (key == QStringLiteral("send-partially-failed")) {
    return MailsyncHandler::tr(
        "the message reached only some of the recipients (%1)")
        .arg(info);
  } else if (key == QStringLiteral("smtp-auth-disabled")) {
    return MailsyncHandler::tr(
        "the mail server does not let this account send mail through SMTP");
  } else if (key == QStringLiteral("no-sent-folder")) {
    return MailsyncHandler::tr(
        "the account has no Sent folder; sync it, then try again");
  }
  QString text = info;
  if (text.isEmpty()) {
    text = key;
  } else if (!key.isEmpty() && !info.contains(key)) {
    text = QStringLiteral("%1 (%2)").arg(info, key);
  }
  return QStringLiteral("mailsync: %1").arg(text);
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
      *error = MailsyncHandler::tr("MailSync did not create a database");
    }
    return result;
  }

  const QString connection_name =
      ThreadConnectionName(QStringLiteral("mailsync_%1").arg(account_id));
  {
    QSqlDatabase database =
        QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection_name);
    database.setDatabaseName(database_path);
    if (!database.open()) {
      if (error != nullptr) {
        *error = MailsyncHandler::tr("could not open the MailSync database: %1")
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
          *error = MailsyncHandler::tr("could not read messages: %1")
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

          result.push_back(MessageFromJson(model));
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

/**
 * @brief Reads labels and their newest messages from the MailSync database.
 */
std::vector<MailsyncLabel> LoadLabelsFromDatabase(const QString& config_dir,
                                                  const QString& account_id,
                                                  int max_messages_per_label,
                                                  QString* error) {
  std::vector<MailsyncLabel> result;
  const QString database_path = config_dir + QStringLiteral("/edgehill.db");
  if (!QFileInfo::exists(database_path)) {
    if (error != nullptr) {
      *error = MailsyncHandler::tr("MailSync database not found; sync first");
    }
    return result;
  }

  const QString connection_name =
      ThreadConnectionName(QStringLiteral("labels_%1").arg(account_id));
  {
    QSqlDatabase database =
        QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection_name);
    database.setDatabaseName(database_path);
    if (!database.open()) {
      if (error != nullptr) {
        *error = MailsyncHandler::tr("could not open the MailSync database: %1")
                     .arg(database.lastError().text());
      }
    } else {
      QSqlQuery label_query(database);
      if (!label_query.exec(QStringLiteral(
              "SELECT id, path, role FROM Label ORDER BY path COLLATE "
              "NOCASE"))) {
        if (error != nullptr) {
          *error = MailsyncHandler::tr("could not read labels: %1")
                       .arg(label_query.lastError().text());
        }
      } else {
        while (label_query.next()) {
          MailsyncLabel label;
          label.id = label_query.value(0).toString();
          label.path = label_query.value(1).toString();
          label.role = label_query.value(2).toString();
          label.source = QStringLiteral("label");
          if (label.path.isEmpty()) {
            continue;
          }

          const QString flag = FlagForRole(label.role);
          QSqlQuery message_query(database);
          if (!flag.isEmpty()) {
            message_query.prepare(
                QStringLiteral("SELECT m.data FROM Message m "
                               "WHERE EXISTS (SELECT 1 FROM "
                               "json_each(json_extract(m.data, '$.labels')) j "
                               "WHERE j.value = ?) "
                               "ORDER BY m.date DESC LIMIT ?"));
            message_query.addBindValue(flag);
          } else {
            message_query.prepare(
                QStringLiteral("SELECT m.data FROM Message m "
                               "JOIN MessageFolder mf ON mf.messageId = m.id "
                               "JOIN json_each(mf.remoteXGMLabels) j "
                               "WHERE j.value = ? "
                               "GROUP BY m.id "
                               "ORDER BY m.date DESC LIMIT ?"));
            message_query.addBindValue(label.path);
          }
          message_query.addBindValue(
              max_messages_per_label > 0 ? max_messages_per_label : -1);
          if (!message_query.exec()) {
            continue;
          }
          while (message_query.next()) {
            const QJsonObject model =
                QJsonDocument::fromJson(message_query.value(0).toByteArray())
                    .object();
            if (!model.isEmpty()) {
              label.messages.push_back(MessageFromJson(model));
            }
          }

          QSqlQuery count_query(database);
          if (!flag.isEmpty()) {
            count_query.prepare(
                QStringLiteral("SELECT COUNT(*) FROM Message m "
                               "WHERE EXISTS (SELECT 1 FROM "
                               "json_each(json_extract(m.data, '$.labels')) j "
                               "WHERE j.value = ?)"));
            count_query.addBindValue(flag);
          } else {
            count_query.prepare(
                QStringLiteral("SELECT COUNT(DISTINCT m.id) FROM Message m "
                               "JOIN MessageFolder mf ON mf.messageId = m.id "
                               "JOIN json_each(mf.remoteXGMLabels) j "
                               "WHERE j.value = ?"));
            count_query.addBindValue(label.path);
          }
          if (count_query.exec() && count_query.next()) {
            label.total_messages = count_query.value(0).toInt();
          }

          result.push_back(std::move(label));
        }
      }

      QSqlQuery folder_query(database);
      if (folder_query.exec(QStringLiteral(
              "SELECT id, path, role FROM Folder ORDER BY path COLLATE "
              "NOCASE"))) {
        while (folder_query.next()) {
          MailsyncLabel label;
          label.id = folder_query.value(0).toString();
          label.path = folder_query.value(1).toString();
          label.role = folder_query.value(2).toString();
          label.source = QStringLiteral("folder");
          if (label.path.isEmpty()) {
            continue;
          }

          QSqlQuery message_query(database);
          message_query.prepare(
              QStringLiteral("SELECT m.data FROM Message m "
                             "JOIN MessageFolder mf ON mf.messageId = m.id "
                             "WHERE mf.folderId = ? "
                             "GROUP BY m.id "
                             "ORDER BY m.date DESC LIMIT ?"));
          message_query.addBindValue(label.id);
          message_query.addBindValue(
              max_messages_per_label > 0 ? max_messages_per_label : -1);
          if (message_query.exec()) {
            while (message_query.next()) {
              const QJsonObject model =
                  QJsonDocument::fromJson(message_query.value(0).toByteArray())
                      .object();
              if (!model.isEmpty()) {
                label.messages.push_back(MessageFromJson(model));
              }
            }
          }

          QSqlQuery count_query(database);
          count_query.prepare(QStringLiteral(
              "SELECT COUNT(DISTINCT mf.messageId) FROM MessageFolder mf "
              "WHERE mf.folderId = ?"));
          count_query.addBindValue(label.id);
          if (count_query.exec() && count_query.next()) {
            label.total_messages = count_query.value(0).toInt();
          }

          result.push_back(std::move(label));
        }
      }

      MailsyncLabel unread;
      unread.id = QStringLiteral("unread");
      unread.path = QStringLiteral("Unread");
      unread.role = QStringLiteral("unread");
      unread.source = QStringLiteral("unread");
      QSqlQuery unread_messages(database);
      unread_messages.prepare(
          QStringLiteral("SELECT m.data FROM Message m "
                         "WHERE json_extract(m.data, '$.unread') = 1 "
                         "ORDER BY m.date DESC LIMIT ?"));
      unread_messages.addBindValue(
          max_messages_per_label > 0 ? max_messages_per_label : -1);
      if (unread_messages.exec()) {
        while (unread_messages.next()) {
          const QJsonObject model =
              QJsonDocument::fromJson(unread_messages.value(0).toByteArray())
                  .object();
          if (!model.isEmpty()) {
            unread.messages.push_back(MessageFromJson(model));
          }
        }
      }
      QSqlQuery unread_count(database);
      unread_count.prepare(
          QStringLiteral("SELECT COUNT(*) FROM Message m "
                         "WHERE json_extract(m.data, '$.unread') = 1"));
      if (unread_count.exec() && unread_count.next()) {
        unread.total_messages = unread_count.value(0).toInt();
      }
      result.push_back(std::move(unread));

      const auto priority = [](const QString& role) {
        if (role == QStringLiteral("inbox")) return 0;
        if (role == QStringLiteral("unread")) return 1;
        if (role == QStringLiteral("all")) return 2;
        if (role == QStringLiteral("sent")) return 3;
        if (role == QStringLiteral("drafts")) return 4;
        if (role == QStringLiteral("starred")) return 5;
        if (role == QStringLiteral("important")) return 6;
        if (role == QStringLiteral("spam")) return 7;
        if (role == QStringLiteral("trash")) return 8;
        if (role == QStringLiteral("snoozed")) return 9;
        return 100;
      };
      std::sort(
          result.begin(), result.end(),
          [&priority](const MailsyncLabel& left, const MailsyncLabel& right) {
            const int left_priority = priority(left.role);
            const int right_priority = priority(right.role);
            if (left_priority != right_priority) {
              return left_priority < right_priority;
            }
            return left.path.compare(right.path, Qt::CaseInsensitive) < 0;
          });

      database.close();
    }
  }
  QSqlDatabase::removeDatabase(connection_name);
  return result;
}

/**
 * @brief Reads a cached message body from the MailSync database.
 */
MailsyncBody LoadMessageBodyFromDatabase(const QString& config_dir,
                                         const QString& message_id,
                                         QString* error) {
  MailsyncBody result;
  result.message_id = message_id;
  const QString database_path = config_dir + QStringLiteral("/edgehill.db");
  if (!QFileInfo::exists(database_path)) {
    if (error != nullptr) {
      *error = MailsyncHandler::tr("MailSync database not found; sync first");
    }
    return result;
  }

  const QString connection_name =
      ThreadConnectionName(QStringLiteral("body_%1").arg(message_id));
  {
    QSqlDatabase database =
        QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection_name);
    database.setDatabaseName(database_path);
    if (!database.open()) {
      if (error != nullptr) {
        *error = MailsyncHandler::tr("could not open the MailSync database: %1")
                     .arg(database.lastError().text());
      }
    } else {
      QSqlQuery query(database);
      query.prepare(QStringLiteral(
          "SELECT m.data, b.value FROM Message m "
          "LEFT JOIN MessageBody b ON b.id = m.id WHERE m.id = ?"));
      query.addBindValue(message_id);
      if (!query.exec()) {
        if (error != nullptr) {
          *error = MailsyncHandler::tr("could not read the message: %1")
                       .arg(query.lastError().text());
        }
      } else if (!query.next()) {
        if (error != nullptr) {
          *error = MailsyncHandler::tr("message not found");
        }
      } else {
        const QJsonObject model =
            QJsonDocument::fromJson(query.value(0).toByteArray()).object();
        result.subject = model.value(QStringLiteral("subject")).toString();
        result.from = FormatFrom(model.value(QStringLiteral("from")).toArray());
        result.is_plaintext = model.value(QStringLiteral("plaintext")).toBool();
        result.body = query.value(1).toString();
        if (result.body.isEmpty()) {
          if (error != nullptr) {
            *error = MailsyncHandler::tr("message body is not cached yet");
          }
        }
      }
      database.close();
    }
  }
  QSqlDatabase::removeDatabase(connection_name);
  return result;
}

}  // namespace

std::vector<MailsyncLabel> MailsyncHandler::FetchLabelsWithMessages(
    const models::AccountInfo& account, int max_messages_per_label,
    QString* error) {
  if (error != nullptr) {
    error->clear();
  }
  const QString config_dir = PrepareConfigDir(account);
  if (config_dir.isEmpty()) {
    if (error != nullptr) {
      *error = tr("could not create the MailSync data directory");
    }
    return {};
  }
  return LoadLabelsFromDatabase(config_dir, account.id, max_messages_per_label,
                                error);
}

std::vector<MailsyncContact> MailsyncHandler::FetchContacts(
    const models::AccountInfo& account, int limit, QString* error) {
  if (error != nullptr) {
    error->clear();
  }
  std::vector<MailsyncContact> result;
  const QString config_dir = PrepareConfigDir(account);
  if (config_dir.isEmpty()) {
    if (error != nullptr) {
      *error = tr("could not create the MailSync data directory");
    }
    return result;
  }
  const QString database_path = config_dir + QStringLiteral("/edgehill.db");
  if (!QFileInfo::exists(database_path)) {
    if (error != nullptr) {
      *error = tr("MailSync database not found; sync first");
    }
    return result;
  }

  const QString connection_name =
      ThreadConnectionName(QStringLiteral("contacts_%1").arg(account.id));
  {
    QSqlDatabase database =
        QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection_name);
    database.setDatabaseName(database_path);
    database.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
    if (!database.open()) {
      if (error != nullptr) {
        *error = tr("could not open the MailSync database: %1")
                     .arg(database.lastError().text());
      }
    } else {
      QSqlQuery query(database);
      query.prepare(QStringLiteral(
          "SELECT email, json_extract(data, '$.name'), refs FROM Contact "
          "WHERE hidden = 0 AND email != '' "
          "ORDER BY refs DESC LIMIT ?"));
      query.addBindValue(limit);
      if (!query.exec()) {
        if (error != nullptr) {
          *error = tr("could not read contacts: %1")
                       .arg(query.lastError().text());
        }
      } else {
        while (query.next()) {
          MailsyncContact contact;
          contact.email = query.value(0).toString();
          contact.name = query.value(1).toString();
          contact.refs = query.value(2).toInt();
          result.push_back(std::move(contact));
        }
      }
      database.close();
    }
  }
  QSqlDatabase::removeDatabase(connection_name);
  return result;
}

std::vector<MailsyncMessage> MailsyncHandler::FetchMessagesForLabel(
    const models::AccountInfo& account, const MailsyncLabel& label, int offset,
    int limit, QString* error) {
  if (error != nullptr) {
    error->clear();
  }

  const QString config_dir = PrepareConfigDir(account);
  if (config_dir.isEmpty()) {
    if (error != nullptr) {
      *error = tr("could not create the MailSync data directory");
    }
    return {};
  }

  const QString database_path = config_dir + QStringLiteral("/edgehill.db");
  if (!QFileInfo::exists(database_path)) {
    if (error != nullptr) {
      *error = tr("MailSync database not found; sync first");
    }
    return {};
  }

  std::vector<MailsyncMessage> result;
  const QString connection_name =
      ThreadConnectionName(QStringLiteral("page_%1_%2").arg(account.id, label.id));
  {
    QSqlDatabase database =
        QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection_name);
    database.setDatabaseName(database_path);
    if (!database.open()) {
      if (error != nullptr) {
        *error = tr("could not open the MailSync database: %1")
                     .arg(database.lastError().text());
      }
    } else {
      QSqlQuery query = CreateMessagePageQuery(database, label, limit, offset);
      if (!query.exec()) {
        if (error != nullptr) {
          *error = tr("could not read messages: %1")
                       .arg(query.lastError().text());
        }
      } else {
        while (query.next()) {
          const QJsonObject model =
              QJsonDocument::fromJson(query.value(0).toByteArray()).object();
          if (!model.isEmpty()) {
            result.push_back(MessageFromJson(model));
          }
        }
      }
      database.close();
    }
  }
  QSqlDatabase::removeDatabase(connection_name);
  return result;
}

MailsyncBody MailsyncHandler::FetchMessageBody(
    const models::AccountInfo& account, const QString& message_id,
    QString* error) {
  if (error != nullptr) {
    error->clear();
  }
  const QString config_dir = PrepareConfigDir(account);
  if (config_dir.isEmpty()) {
    if (error != nullptr) {
      *error = tr("could not create the MailSync data directory");
    }
    return {};
  }
  return LoadMessageBodyFromDatabase(config_dir, message_id, error);
}

MailsyncBody MailsyncHandler::FetchMessageBodyOnDemand(
    const models::AccountInfo& account, const QString& message_id,
    int timeout_ms, QString* error) {
  if (error != nullptr) {
    error->clear();
  }

  const QString config_dir = PrepareConfigDir(account);
  if (config_dir.isEmpty()) {
    if (error != nullptr) {
      *error = tr("could not create the MailSync data directory");
    }
    return {};
  }

  MailsyncBody cached =
      LoadMessageBodyFromDatabase(config_dir, message_id, error);
  if (!cached.body.isEmpty()) {
    return cached;
  }
  // "not cached yet" is the expected state that triggers the fetch below.
  if (error != nullptr) {
    error->clear();
  }

  const QString binary = FindMailsyncBinary();
  if (binary.isEmpty()) {
    if (error != nullptr) {
      *error = tr(
          "mailsync binary not found; build lib/mailspring_sync or set "
          "MAILSYNC_BIN");
    }
    return {};
  }
  if (account.imap_addr.isEmpty() || account.smtp_addr.isEmpty()) {
    if (error != nullptr) {
      *error = tr("GOA account has no IMAP or SMTP host");
    }
    return {};
  }

  const bool oauth2 = account.imap_auth_type == models::AuthType::kOauth2Auth;
  if (oauth2 && account.account_path.isEmpty()) {
    if (error != nullptr) {
      *error =
          QStringLiteral("GOA account has no D-Bus path for token refresh");
    }
    return {};
  }
  if (!oauth2 && account.password.isEmpty()) {
    if (error != nullptr) {
      *error = MissingPasswordError(account);
    }
    return {};
  }

  const QString launchable = PrepareLaunchableBinary(binary, config_dir);
  const QString account_json = BuildAccountJson(account);

  std::unique_ptr<GoaTokenServer> token_server;
  if (oauth2) {
    GoaAccountHandler goa_handler;
    const QString account_path = account.account_path;
    token_server = std::make_unique<GoaTokenServer>(
        [goa_handler, account_path](int* expires_in) {
          return goa_handler.FetchOAuth2AccessToken(account_path, expires_in);
        });
    QString server_error;
    if (!token_server->Start(&server_error)) {
      if (error != nullptr) {
        *error = tr("could not start the GOA token endpoint: %1")
                     .arg(server_error);
      }
      return {};
    }
  }

  QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
  environment.insert(QStringLiteral("CONFIG_DIR_PATH"), config_dir);
  environment.insert(QStringLiteral("IDENTITY_SERVER"),
                     QStringLiteral("http://127.0.0.1:9/unreachable"));
  environment.insert(QStringLiteral("WORKER_STATE_EVENTS"),
                     QStringLiteral("1"));
  if (token_server) {
    environment.insert(QStringLiteral("MAILSYNC_OAUTH_TOKEN_URL"),
                       token_server->url());
  }

  QProcess sync;
  sync.setProcessEnvironment(environment);
  sync.setProcessChannelMode(QProcess::SeparateChannels);
  sync.start(launchable,
             QStringList{QStringLiteral("--mode"), QStringLiteral("sync")});
  if (!sync.waitForStarted(kStartTimeoutMs)) {
    if (error != nullptr) {
      *error = tr("could not start mailsync: %1")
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
      *error = tr("could not send the account to mailsync: %1")
                   .arg(sync.errorString());
    }
    return {};
  }

  QElapsedTimer timer;
  timer.start();
  QElapsedTimer send_timer;
  send_timer.start();
  QByteArray buffer;
  QString service_error;
  bool need_bodies_accepted = false;
  MailsyncBody result;

  while (timer.elapsed() < timeout_ms && sync.state() != QProcess::NotRunning) {
    QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);

    QString body_error;
    MailsyncBody candidate =
        LoadMessageBodyFromDatabase(config_dir, message_id, &body_error);
    if (!candidate.body.isEmpty()) {
      result = candidate;
      break;
    }

    if (!need_bodies_accepted && send_timer.elapsed() >= 2000) {
      QJsonObject packet;
      packet.insert(QStringLiteral("type"), QStringLiteral("need-bodies"));
      QJsonArray ids;
      ids.append(message_id);
      packet.insert(QStringLiteral("ids"), ids);
      sync.write(QJsonDocument(packet).toJson(QJsonDocument::Compact) + "\n");
      sync.waitForBytesWritten(kStartTimeoutMs);
      send_timer.restart();
    }

    if (sync.waitForReadyRead(200)) {
      buffer += sync.readAllStandardOutput();
      int newline = -1;
      while ((newline = buffer.indexOf('\n')) >= 0) {
        const QByteArray line = buffer.left(newline).trimmed();
        buffer.remove(0, newline + 1);
        if (line.isEmpty()) {
          continue;
        }

        const QJsonDocument document = QJsonDocument::fromJson(line);
        if (!document.isObject()) {
          continue;
        }
        const QJsonObject object = document.object();
        if (object.value(QStringLiteral("type")).toString() ==
                QStringLiteral("worker-state") &&
            object.value(QStringLiteral("handled")).toString() ==
                QStringLiteral("need-bodies") &&
            object.value(QStringLiteral("interrupted")).toBool()) {
          need_bodies_accepted = true;
        }

        const QJsonValue stream_error = object.value(QStringLiteral("error"));
        if (!stream_error.isUndefined() && !stream_error.isNull()) {
          service_error = stream_error.toString();
        }
      }
    }
  }

  sync.terminate();
  if (!sync.waitForFinished(kTerminateTimeoutMs)) {
    sync.kill();
    sync.waitForFinished(kTerminateTimeoutMs);
  }

  if (result.body.isEmpty()) {
    QString body_error;
    result = LoadMessageBodyFromDatabase(config_dir, message_id, &body_error);
  }
  if (result.body.isEmpty()) {
    if (error != nullptr) {
      if (!service_error.isEmpty()) {
        *error = QStringLiteral("mailsync: %1").arg(service_error);
      } else {
        *error = tr("timed out fetching the message body");
      }
    }
    return {};
  }
  return result;
}

MailsyncBody MailsyncHandler::FetchMessageBodyBlocking(
    const models::AccountInfo& account, const QString& message_id,
    const QString& token_url, int timeout_ms, QString* error) {
  if (error != nullptr) {
    error->clear();
  }

  const QString config_dir = PrepareConfigDir(account);
  if (config_dir.isEmpty()) {
    if (error != nullptr) {
      *error = tr("could not create the MailSync data directory");
    }
    return {};
  }

  MailsyncBody cached =
      LoadMessageBodyFromDatabase(config_dir, message_id, error);
  if (!cached.body.isEmpty()) {
    return cached;
  }
  if (error != nullptr) {
    error->clear();
  }

  const QString binary = FindMailsyncBinary();
  if (binary.isEmpty()) {
    if (error != nullptr) {
      *error = tr(
          "mailsync binary not found; build lib/mailspring_sync or set "
          "MAILSYNC_BIN");
    }
    return {};
  }
  if (account.imap_addr.isEmpty() || account.smtp_addr.isEmpty()) {
    if (error != nullptr) {
      *error = tr("GOA account has no IMAP or SMTP host");
    }
    return {};
  }

  const bool oauth2 = account.imap_auth_type == models::AuthType::kOauth2Auth;
  if (oauth2 && token_url.isEmpty()) {
    if (error != nullptr) {
      *error = tr("no OAuth2 token endpoint was provided");
    }
    return {};
  }
  if (!oauth2 && account.password.isEmpty()) {
    if (error != nullptr) {
      *error = MissingPasswordError(account);
    }
    return {};
  }

  const QString launchable = PrepareLaunchableBinary(binary, config_dir);
  const QString account_json = BuildAccountJson(account);

  QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
  environment.insert(QStringLiteral("CONFIG_DIR_PATH"), config_dir);
  environment.insert(QStringLiteral("IDENTITY_SERVER"),
                     QStringLiteral("http://127.0.0.1:9/unreachable"));
  environment.insert(QStringLiteral("WORKER_STATE_EVENTS"),
                     QStringLiteral("1"));
  if (!token_url.isEmpty()) {
    environment.insert(QStringLiteral("MAILSYNC_OAUTH_TOKEN_URL"), token_url);
  }

  QProcess sync;
  sync.setProcessEnvironment(environment);
  sync.setProcessChannelMode(QProcess::SeparateChannels);
  sync.start(launchable,
             QStringList{QStringLiteral("--mode"), QStringLiteral("sync")});
  if (!sync.waitForStarted(kStartTimeoutMs)) {
    if (error != nullptr) {
      *error = tr("could not start mailsync: %1")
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
      *error = tr("could not send the account to mailsync: %1")
                   .arg(sync.errorString());
    }
    return {};
  }

  QElapsedTimer timer;
  timer.start();
  QElapsedTimer send_timer;
  send_timer.start();
  QByteArray buffer;
  QString service_error;
  bool need_bodies_accepted = false;
  MailsyncBody result;

  while (timer.elapsed() < timeout_ms && sync.state() != QProcess::NotRunning) {
    QString body_error;
    MailsyncBody candidate =
        LoadMessageBodyFromDatabase(config_dir, message_id, &body_error);
    if (!candidate.body.isEmpty()) {
      result = candidate;
      break;
    }

    if (!need_bodies_accepted && send_timer.elapsed() >= 2000) {
      QJsonObject packet;
      packet.insert(QStringLiteral("type"), QStringLiteral("need-bodies"));
      QJsonArray ids;
      ids.append(message_id);
      packet.insert(QStringLiteral("ids"), ids);
      sync.write(QJsonDocument(packet).toJson(QJsonDocument::Compact) + "\n");
      sync.waitForBytesWritten(kStartTimeoutMs);
      send_timer.restart();
    }

    if (sync.waitForReadyRead(200)) {
      buffer += sync.readAllStandardOutput();
      int newline = -1;
      while ((newline = buffer.indexOf('\n')) >= 0) {
        const QByteArray line = buffer.left(newline).trimmed();
        buffer.remove(0, newline + 1);
        if (line.isEmpty()) {
          continue;
        }

        const QJsonDocument document = QJsonDocument::fromJson(line);
        if (!document.isObject()) {
          continue;
        }
        const QJsonObject object = document.object();
        if (object.value(QStringLiteral("type")).toString() ==
                QStringLiteral("worker-state") &&
            object.value(QStringLiteral("handled")).toString() ==
                QStringLiteral("need-bodies") &&
            object.value(QStringLiteral("interrupted")).toBool()) {
          need_bodies_accepted = true;
        }

        const QJsonValue stream_error = object.value(QStringLiteral("error"));
        if (!stream_error.isUndefined() && !stream_error.isNull()) {
          service_error = stream_error.toString();
        }
      }
    }
  }

  sync.terminate();
  if (!sync.waitForFinished(kTerminateTimeoutMs)) {
    sync.kill();
    sync.waitForFinished(kTerminateTimeoutMs);
  }

  if (result.body.isEmpty()) {
    QString body_error;
    result = LoadMessageBodyFromDatabase(config_dir, message_id, &body_error);
  }
  if (result.body.isEmpty()) {
    if (error != nullptr) {
      if (!service_error.isEmpty()) {
        *error = QStringLiteral("mailsync: %1").arg(service_error);
      } else {
        *error = tr("timed out fetching the message body");
      }
    }
    return {};
  }
  return result;
}

bool MailsyncHandler::SendMessageBlocking(const models::AccountInfo& account,
                                          const MailsyncOutgoing& message,
                                          const QString& token_url,
                                          QString* error,
                                          const std::atomic_bool* cancel) {
  const auto fail = [error](const QString& text) {
    if (error != nullptr) {
      *error = text;
    }
    return false;
  };
  if (error != nullptr) {
    error->clear();
  }

  const QString config_dir = PrepareConfigDir(account);
  if (config_dir.isEmpty()) {
    return fail(tr("could not create the MailSync data directory"));
  }
  // MailSync looks up the Sent folder in it.
  if (!QFileInfo::exists(config_dir + QStringLiteral("/edgehill.db"))) {
    return fail(tr("MailSync database not found; sync first"));
  }
  const QString binary = FindMailsyncBinary();
  if (binary.isEmpty()) {
    return fail(
        tr("mailsync binary not found; build lib/mailspring_sync or set "
           "MAILSYNC_BIN"));
  }
  if (account.imap_addr.isEmpty() || account.smtp_addr.isEmpty()) {
    return fail(tr("GOA account has no IMAP or SMTP host"));
  }
  const bool oauth2 = account.imap_auth_type == models::AuthType::kOauth2Auth;
  if (oauth2 && token_url.isEmpty()) {
    return fail(tr("no OAuth2 token endpoint was provided"));
  }
  if (!oauth2 && account.password.isEmpty()) {
    return fail(MissingPasswordError(account));
  }

  QStringList staged_dirs;
  const auto unstage = [&staged_dirs]() {
    for (const QString& dir : staged_dirs) {
      QDir(dir).removeRecursively();
    }
  };
  QJsonArray files;
  for (const QString& path : message.attachments) {
    QString staged_dir;
    QString stage_error;
    const QJsonObject file =
        StageAttachment(config_dir, account.id, path, &staged_dir, &stage_error);
    if (file.isEmpty()) {
      unstage();
      return fail(stage_error);
    }
    staged_dirs.append(staged_dir);
    files.append(file);
  }

  // The Message-ID, by which MailSync also finds the copy in Sent.
  QString domain = account.email.section(u'@', 1);
  if (domain.isEmpty()) {
    domain = QStringLiteral("gxde-mail.localhost");
  }
  const QString header_message_id =
      QUuid::createUuid().toString(QUuid::WithoutBraces).toUpper() + u'@' +
      domain;

  QJsonObject from;
  from.insert(QStringLiteral("email"), account.email);
  // GOA may give the address as the name; "a@b" <a@b> helps no one.
  if (!account.full_name.isEmpty() &&
      account.full_name.compare(account.email, Qt::CaseInsensitive) != 0) {
    from.insert(QStringLiteral("name"), account.full_name);
  }

  QJsonObject draft;
  // A new model: MailSync reads the version of every model it builds.
  draft.insert(QStringLiteral("v"), 0);
  draft.insert(QStringLiteral("aid"), account.id);
  draft.insert(QStringLiteral("hMsgId"), header_message_id);
  draft.insert(QStringLiteral("subject"), message.subject);
  draft.insert(QStringLiteral("body"), message.html);
  draft.insert(QStringLiteral("plaintext"), false);
  draft.insert(QStringLiteral("from"), QJsonArray{from});
  draft.insert(QStringLiteral("to"), AddressesToJson(message.to));
  draft.insert(QStringLiteral("cc"), AddressesToJson(message.cc));
  draft.insert(QStringLiteral("bcc"), AddressesToJson(message.bcc));
  draft.insert(QStringLiteral("replyTo"), QJsonArray());
  draft.insert(QStringLiteral("files"), files);
  draft.insert(QStringLiteral("metadata"), QJsonArray());

  const QString task_id =
      QStringLiteral("gxde-send-") + QUuid::createUuid().toString(QUuid::Id128);
  QJsonObject task;
  task.insert(QStringLiteral("__cls"), QStringLiteral("SendDraftTask"));
  task.insert(QStringLiteral("id"), task_id);
  task.insert(QStringLiteral("aid"), account.id);
  task.insert(QStringLiteral("status"), QStringLiteral("local"));
  task.insert(QStringLiteral("draft"), draft);

  QJsonObject packet;
  packet.insert(QStringLiteral("type"), QStringLiteral("queue-task"));
  packet.insert(QStringLiteral("task"), task);

  const QString launchable = PrepareLaunchableBinary(binary, config_dir);
  QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
  environment.insert(QStringLiteral("CONFIG_DIR_PATH"), config_dir);
  environment.insert(QStringLiteral("IDENTITY_SERVER"),
                     QStringLiteral("http://127.0.0.1:9/unreachable"));
  environment.insert(QStringLiteral("WORKER_STATE_EVENTS"), QStringLiteral("1"));
  if (!token_url.isEmpty()) {
    environment.insert(QStringLiteral("MAILSYNC_OAUTH_TOKEN_URL"), token_url);
  }

  QProcess sync;
  sync.setProcessEnvironment(environment);
  sync.setProcessChannelMode(QProcess::SeparateChannels);
  sync.start(launchable,
             QStringList{QStringLiteral("--mode"), QStringLiteral("sync")});
  if (!sync.waitForStarted(kStartTimeoutMs)) {
    unstage();
    return fail(tr("could not start mailsync: %1").arg(sync.errorString()));
  }
  sync.write(BuildAccountJson(account).toUtf8());
  sync.write("\nnull\n");
  sync.write(QJsonDocument(packet).toJson(QJsonDocument::Compact) + "\n");
  if (!sync.waitForBytesWritten(kStartTimeoutMs)) {
    sync.kill();
    sync.waitForFinished(kTerminateTimeoutMs);
    unstage();
    return fail(tr("could not send the account to mailsync: %1")
                    .arg(sync.errorString()));
  }

  enum class Outcome { kWaiting, kDone, kNoConnection, kCancelled, kTimedOut };
  Outcome outcome = Outcome::kWaiting;
  // MailSync started handing the message to the server; it may be sent.
  bool handed_over = false;
  bool cancel_recorded = false;
  QJsonObject task_error;
  QString service_error;
  QByteArray buffer;

  // Reads MailSync's output; tells what happened to the task.
  const auto read_output = [&]() {
    buffer += sync.readAllStandardOutput();
    int newline = -1;
    while ((newline = buffer.indexOf('\n')) >= 0) {
      const QByteArray line = buffer.left(newline).trimmed();
      buffer.remove(0, newline + 1);
      const QJsonObject object = QJsonDocument::fromJson(line).object();
      if (object.isEmpty()) {
        continue;
      }
      const QString type = object.value(QStringLiteral("type")).toString();
      if (type == QStringLiteral("persist") &&
          object.value(QStringLiteral("modelClass")).toString() ==
              QStringLiteral("Task")) {
        for (const QJsonValue& value :
             object.value(QStringLiteral("modelJSONs")).toArray()) {
          const QJsonObject model = value.toObject();
          if (model.value(QStringLiteral("id")).toString() != task_id) {
            continue;
          }
          handed_over = handed_over ||
                        model.value(QStringLiteral("_performRemoteRan")).toBool();
          cancel_recorded = cancel_recorded ||
                            model.value(QStringLiteral("should_cancel")).toBool();
          const QString status = model.value(QStringLiteral("status")).toString();
          if (status == QStringLiteral("complete") ||
              status == QStringLiteral("cancelled")) {
            task_error = model.value(QStringLiteral("error")).toObject();
            outcome = status == QStringLiteral("complete") ? Outcome::kDone
                                                           : Outcome::kCancelled;
          }
        }
      } else if (type == QStringLiteral("worker-state") &&
                 object.value(QStringLiteral("state")).toString() ==
                     QStringLiteral("sleeping") &&
                 object.value(QStringLiteral("error")).toBool() &&
                 !handed_over && outcome == Outcome::kWaiting) {
        // A worker could not reach or sign in to the server, and waits
        // minutes before trying again; the send would wait as long.
        outcome = Outcome::kNoConnection;
      }
      const QJsonValue stream_error = object.value(QStringLiteral("error"));
      if (stream_error.isString()) {
        service_error = stream_error.toString();
      }
    }
  };

  QElapsedTimer timer;
  timer.start();
  while (outcome == Outcome::kWaiting && sync.state() != QProcess::NotRunning) {
    if (cancel != nullptr && cancel->load()) {
      outcome = Outcome::kCancelled;
      break;
    }
    if (timer.elapsed() >= kSendTimeoutMs) {
      outcome = Outcome::kTimedOut;
      break;
    }
    if (sync.waitForReadyRead(200)) {
      read_output();
    }
  }
  if (sync.state() == QProcess::NotRunning) {
    read_output();
  }

  // A task left queued would go out at the next sync, long after the person
  // was told it failed; call it off first.
  const bool finished = outcome == Outcome::kDone ||
                        (outcome == Outcome::kCancelled && cancel_recorded);
  if (!finished && sync.state() != QProcess::NotRunning) {
    QJsonObject cancel_packet;
    cancel_packet.insert(QStringLiteral("type"), QStringLiteral("cancel-task"));
    cancel_packet.insert(QStringLiteral("taskId"), task_id);
    sync.write(QJsonDocument(cancel_packet).toJson(QJsonDocument::Compact) +
               "\n");
    sync.waitForBytesWritten(kStartTimeoutMs);
    QElapsedTimer cancel_timer;
    cancel_timer.start();
    while (!cancel_recorded && cancel_timer.elapsed() < kCancelTimeoutMs &&
           sync.state() != QProcess::NotRunning) {
      if (sync.waitForReadyRead(100)) {
        read_output();
      }
    }
  }

  sync.terminate();
  if (!sync.waitForFinished(kTerminateTimeoutMs)) {
    sync.kill();
    sync.waitForFinished(kTerminateTimeoutMs);
  }
  unstage();

  if (outcome == Outcome::kDone) {
    if (task_error.isEmpty()) {
      return true;
    }
    return fail(TaskErrorText(task_error));
  }
  if (handed_over) {
    return fail(tr("it is not known whether the message was sent; look in the "
                   "Sent folder before sending it again"));
  }
  switch (outcome) {
    case Outcome::kNoConnection:
      return fail(tr("could not connect to the mail server"));
    case Outcome::kCancelled:
      return fail(tr("sending was cancelled"));
    case Outcome::kTimedOut:
      return fail(tr("timed out sending the message"));
    default:
      return fail(service_error.isEmpty()
                      ? tr("mailsync stopped before sending the message")
                      : QStringLiteral("mailsync: %1").arg(service_error));
  }
}

namespace {

/**
 * @brief Says what went wrong signing in to a server, from MailCore's error
 *        name.
 */
QString DescribeTestFailure(const QString& service, const QString& error) {
  const bool smtp = service == QStringLiteral("smtp");
  if (error == QStringLiteral("ErrorAuthentication") ||
      error == QStringLiteral("ErrorAuthenticationRequired")) {
    return smtp ? MailsyncHandler::tr(
                      "The SMTP server did not accept the user name or "
                      "password.")
                : MailsyncHandler::tr(
                      "The IMAP server did not accept the user name or "
                      "password.");
  }
  if (error == QStringLiteral("ErrorConnection") ||
      error == QStringLiteral("ErrorNoValidServerFound") ||
      error == QStringLiteral("ErrorInvalidAccount")) {
    return smtp ? MailsyncHandler::tr(
                      "Could not connect to the SMTP server; check its "
                      "address, port and security.")
                : MailsyncHandler::tr(
                      "Could not connect to the IMAP server; check its "
                      "address, port and security.");
  }
  if (error == QStringLiteral("ErrorTLSNotAvailable") ||
      error == QStringLiteral("ErrorStartTLSNotAvailable")) {
    return smtp ? MailsyncHandler::tr(
                      "The SMTP server does not offer this security; try "
                      "another.")
                : MailsyncHandler::tr(
                      "The IMAP server does not offer this security; try "
                      "another.");
  }
  if (error == QStringLiteral("ErrorCertificate")) {
    return MailsyncHandler::tr(
        "The server's certificate is not trusted.  Allow untrusted "
        "certificates only for a server you know.");
  }
  if (error == QStringLiteral("ErrorGmailIMAPNotEnabled")) {
    return MailsyncHandler::tr("IMAP is turned off in the Gmail settings.");
  }
  if (error == QStringLiteral("ErrorGmailApplicationSpecificPasswordRequired") ||
      error == QStringLiteral("ErrorOutlookLoginViaWebBrowser") ||
      error == QStringLiteral("ErrorNeedsConnectToWebmail")) {
    return MailsyncHandler::tr(
        "The provider wants an app password, or a sign-in through its web "
        "site first.");
  }
  if (error == QStringLiteral("ErrorNoImplementedAuthMethods")) {
    return MailsyncHandler::tr(
        "The server offers no sign-in method GXDE Mail knows.");
  }
  return smtp ? MailsyncHandler::tr("The SMTP server reported %1.").arg(error)
              : MailsyncHandler::tr("The IMAP server reported %1.").arg(error);
}

}  // namespace

void MailsyncHandler::RemoveAccountData(const models::AccountInfo& account) {
  // An empty ID and address would make the path the parent of all accounts.
  if (account.id.isEmpty() && account.email.isEmpty()) {
    return;
  }
  QDir(ConfigDirPath(account)).removeRecursively();
}

MailsyncTestResult MailsyncHandler::TestAccountBlocking(
    const models::AccountInfo& account) {
  MailsyncTestResult result;
  const QString binary = FindMailsyncBinary();
  if (binary.isEmpty()) {
    result.message =
        tr("mailsync binary not found; build lib/mailspring_sync or set "
           "MAILSYNC_BIN");
    return result;
  }
  // MailSync keeps a log and its identity there; none of it is wanted.
  QTemporaryDir config_dir;
  if (!config_dir.isValid()) {
    result.message = tr("could not create the MailSync data directory");
    return result;
  }

  QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
  environment.insert(QStringLiteral("CONFIG_DIR_PATH"), config_dir.path());
  environment.insert(QStringLiteral("IDENTITY_SERVER"),
                     QStringLiteral("http://127.0.0.1:9/unreachable"));

  QProcess test;
  test.setProcessEnvironment(environment);
  test.setProcessChannelMode(QProcess::SeparateChannels);
  test.start(PrepareLaunchableBinary(binary, config_dir.path()),
             QStringList{QStringLiteral("--mode"), QStringLiteral("test")});
  if (!test.waitForStarted(kStartTimeoutMs)) {
    result.message = tr("could not start mailsync: %1").arg(test.errorString());
    return result;
  }
  test.write(BuildAccountJson(account).toUtf8());
  test.write("\nnull\n");
  test.closeWriteChannel();
  // Each server may take its time to answer, or to time out.
  if (!test.waitForFinished(kTestTimeoutMs)) {
    test.kill();
    test.waitForFinished(kTerminateTimeoutMs);
    result.message = tr("The servers did not answer in time.");
    return result;
  }

  // One JSON object, the last line of the output.
  QJsonObject response;
  const QList<QByteArray> lines = test.readAllStandardOutput().split('\n');
  for (auto line = lines.rbegin(); line != lines.rend(); ++line) {
    const QJsonDocument document = QJsonDocument::fromJson(line->trimmed());
    if (document.isObject()) {
      response = document.object();
      break;
    }
  }
  if (response.isEmpty()) {
    result.message = tr("mailsync stopped before checking the account");
    result.log = QString::fromUtf8(test.readAllStandardError());
    return result;
  }

  result.log = response.value(QStringLiteral("log")).toString();
  const QJsonValue error = response.value(QStringLiteral("error"));
  if (error.isNull() && test.exitCode() == 0) {
    result.ok = true;
    return result;
  }
  result.service = response.value(QStringLiteral("error_service")).toString();
  result.error = error.toString();
  // Errors that are not MailCore's, such as a missing field, say themselves.
  result.message = result.error.startsWith(QStringLiteral("Error"))
                       ? DescribeTestFailure(result.service, result.error)
                       : result.error;
  return result;
}

QString MailsyncHandler::BodyAsPlainText(const MailsyncBody& body) {
  if (body.is_plaintext) {
    return body.body;
  }
  QTextDocument document;
  document.setHtml(body.body);
  return document.toPlainText();
}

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
    const models::AccountInfo& account, QString* error,
    const std::atomic_bool* cancel) {
  if (error != nullptr) {
    error->clear();
  }

  const QString binary = FindMailsyncBinary();
  if (binary.isEmpty()) {
    if (error != nullptr) {
      *error = tr(
          "mailsync binary not found; build lib/mailspring_sync or set "
          "MAILSYNC_BIN");
    }
    return {};
  }

  if (account.imap_addr.isEmpty() || account.smtp_addr.isEmpty()) {
    if (error != nullptr) {
      *error = tr("GOA account has no IMAP or SMTP host");
    }
    return {};
  }

  const QString config_dir = PrepareConfigDir(account);
  if (config_dir.isEmpty()) {
    if (error != nullptr) {
      *error = tr("could not create the MailSync data directory");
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
        *error = tr("could not start the GOA token endpoint: %1")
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
      *error = tr("could not start mailsync: %1")
                   .arg(migrate.errorString());
    }
    return {};
  }
  if (!migrate.waitForFinished(kMigrateTimeoutMs)) {
    migrate.kill();
    migrate.waitForFinished(kTerminateTimeoutMs);
    if (error != nullptr) {
      *error = tr("mailsync migrate timed out");
    }
    return {};
  }
  if (migrate.exitStatus() != QProcess::NormalExit || migrate.exitCode() != 0) {
    const QString stderr_text =
        QString::fromUtf8(migrate.readAllStandardError()).trimmed();
    if (error != nullptr) {
      *error = tr("mailsync migrate failed: %1")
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
      *error = tr("could not start mailsync: %1")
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
      *error = tr("could not send the account to mailsync: %1")
                   .arg(sync.errorString());
    }
    return {};
  }

  QString service_error;
  QByteArray buffer;
  QElapsedTimer timer;
  timer.start();
  const int timeout_ms = SyncTimeoutMs();

  const auto cancelled = [cancel]() {
    return cancel != nullptr && cancel->load();
  };
  while (timer.elapsed() < timeout_ms && sync.state() != QProcess::NotRunning &&
         !cancelled()) {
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
      *error = tr("mailsync exited before syncing: %1")
                   .arg(stderr_text.left(500));
    }
  }
  return {};
}

}  // namespace utils
}  // namespace mail
}  // namespace gxde
