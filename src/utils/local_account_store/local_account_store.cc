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
 * Stores local account.
 */

// GLib names a struct member "signals", which Qt defines as a macro.
#pragma push_macro("signals")
#undef signals
#include <libsecret/secret.h>
#pragma pop_macro("signals")

#include "src/utils/local_account_store/local_account_store.h"

#include <QDebug>
#include <QDir>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QThread>
#include <QUuid>
#include <QVariant>

namespace gxde {
namespace mail {
namespace utils {
namespace {

const char kImap[] = "imap";
const char kSmtp[] = "smtp";

const SecretSchema* PasswordSchema() {
  static const SecretSchema schema = {
      "org.gxde.Mail.Account",
      SECRET_SCHEMA_NONE,
      {
          {"account-id", SECRET_SCHEMA_ATTRIBUTE_STRING},
          {"protocol", SECRET_SCHEMA_ATTRIBUTE_STRING},
          {nullptr, SECRET_SCHEMA_ATTRIBUTE_STRING},
      },
      0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
  return &schema;
}

// Takes the message out of a GError and frees it.
QString TakeError(GError* error) {
  if (error == nullptr) {
    return {};
  }
  const QString message = QString::fromUtf8(error->message);
  g_error_free(error);
  return message;
}

bool StorePassword(const QString& id, const char* protocol,
                   const QString& label, const QString& password,
                   QString* error) {
  GError* gerror = nullptr;
  const QByteArray id_bytes = id.toUtf8();
  const gboolean stored = secret_password_store_sync(
      PasswordSchema(), SECRET_COLLECTION_DEFAULT, label.toUtf8().constData(),
      password.toUtf8().constData(), nullptr, &gerror, "account-id",
      id_bytes.constData(), "protocol", protocol, nullptr);
  if (!stored) {
    *error = TakeError(gerror);
    return false;
  }
  return true;
}

QString LookupPassword(const QString& id, const char* protocol) {
  GError* gerror = nullptr;
  const QByteArray id_bytes = id.toUtf8();
  gchar* password = secret_password_lookup_sync(
      PasswordSchema(), nullptr, &gerror, "account-id", id_bytes.constData(),
      "protocol", protocol, nullptr);
  const QString message = TakeError(gerror);
  if (!message.isEmpty()) {
    qWarning().noquote() << "Keyring lookup failed:" << message;
  }
  if (password == nullptr) {
    return {};
  }
  const QString result = QString::fromUtf8(password);
  secret_password_free(password);
  return result;
}

/**
 * @brief Opens the database on a connection of the calling thread, creating
 *        the table on first use; removes the connection when it goes.
 */
class Connection {
 public:
  explicit Connection(const QString& path)
      : name_(QStringLiteral("local_accounts@%1")
                  .arg(reinterpret_cast<quintptr>(QThread::currentThreadId()))) {
    QSqlDatabase database =
        QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name_);
    database.setDatabaseName(path);
    if (!database.open()) {
      error_ = database.lastError().text();
      return;
    }
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS accounts ("
            "  id TEXT PRIMARY KEY,"
            "  position INTEGER NOT NULL,"
            "  full_name TEXT NOT NULL DEFAULT '',"
            "  email TEXT NOT NULL,"
            "  imap_host TEXT NOT NULL,"
            "  imap_port INTEGER NOT NULL,"
            "  imap_security INTEGER NOT NULL,"
            "  imap_user TEXT NOT NULL,"
            "  smtp_host TEXT NOT NULL,"
            "  smtp_port INTEGER NOT NULL,"
            "  smtp_security INTEGER NOT NULL,"
            "  smtp_user TEXT NOT NULL,"
            "  allow_insecure_ssl INTEGER NOT NULL DEFAULT 0)"))) {
      error_ = query.lastError().text();
    }
  }

  ~Connection() {
    {
      QSqlDatabase database = QSqlDatabase::database(name_, false);
      database.close();
    }
    QSqlDatabase::removeDatabase(name_);
  }

  QSqlDatabase database() const { return QSqlDatabase::database(name_, false); }
  const QString& error() const { return error_; }

 private:
  QString name_;
  QString error_;
};

}  // namespace

LocalAccountStore::LocalAccountStore() {
  QString base =
      QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  QDir().mkpath(base);
  database_path_ = base + QStringLiteral("/accounts.db");
}

QString LocalAccountStore::NewId() {
  return QStringLiteral("local_") + QUuid::createUuid().toString(QUuid::Id128);
}

std::vector<models::AccountInfo> LocalAccountStore::Load(bool with_passwords,
                                                         QString* error) const {
  std::vector<models::AccountInfo> result;
  if (error != nullptr) {
    error->clear();
  }
  Connection connection(database_path_);
  if (!connection.error().isEmpty()) {
    if (error != nullptr) {
      *error = tr("could not read the local accounts: %1").arg(connection.error());
    }
    return result;
  }

  QSqlQuery query(connection.database());
  if (!query.exec(QStringLiteral(
          "SELECT id, full_name, email, imap_host, imap_port, imap_security, "
          "imap_user, smtp_host, smtp_port, smtp_security, smtp_user, "
          "allow_insecure_ssl FROM accounts ORDER BY position"))) {
    if (error != nullptr) {
      *error = tr("could not read the local accounts: %1")
                   .arg(query.lastError().text());
    }
    return result;
  }
  while (query.next()) {
    models::AccountInfo info;
    info.id = query.value(0).toString();
    info.account_provider = models::AccountProvider::kLocal;
    info.provider_type = QStringLiteral("imap");
    info.full_name = query.value(1).toString();
    info.email = query.value(2).toString();
    info.imap_addr = query.value(3).toString();
    info.imap_port = query.value(4).toInt();
    info.imap_security = static_cast<models::ImapSecurity>(query.value(5).toInt());
    info.imap_user_name = query.value(6).toString();
    info.imap_auth_type = models::AuthType::kPasswordAuth;
    info.smtp_addr = query.value(7).toString();
    info.smtp_port = query.value(8).toInt();
    info.smtp_security = static_cast<models::SmtpSecurity>(query.value(9).toInt());
    info.smtp_user_name = query.value(10).toString();
    info.smtp_auth_type = models::AuthType::kPasswordAuth;
    info.imap_allow_unsafe_ssl = query.value(11).toBool();
    info.smtp_allow_unsafe_ssl = info.imap_allow_unsafe_ssl;
    if (with_passwords) {
      info.imap_password = LookupPassword(info.id, kImap);
      info.smtp_password = LookupPassword(info.id, kSmtp);
      info.password = info.imap_password;
    }
    result.push_back(std::move(info));
  }
  return result;
}

bool LocalAccountStore::Save(const models::AccountInfo& account,
                             QString* error) const {
  QString ignored;
  QString& message = error != nullptr ? *error : ignored;
  message.clear();

  // The passwords first: an account without them would be of no use.
  if (!account.imap_password.isEmpty() &&
      !StorePassword(account.id, kImap,
                     tr("GXDE Mail: %1 (IMAP)").arg(account.email),
                     account.imap_password, &message)) {
    message = tr("could not store the password in the keyring: %1").arg(message);
    return false;
  }
  if (!account.smtp_password.isEmpty() &&
      !StorePassword(account.id, kSmtp,
                     tr("GXDE Mail: %1 (SMTP)").arg(account.email),
                     account.smtp_password, &message)) {
    message = tr("could not store the password in the keyring: %1").arg(message);
    return false;
  }

  Connection connection(database_path_);
  if (!connection.error().isEmpty()) {
    message = tr("could not save the account: %1").arg(connection.error());
    return false;
  }
  QSqlQuery query(connection.database());
  // A new account goes last; an updated one keeps its place.
  query.prepare(QStringLiteral(
      "INSERT INTO accounts (id, position, full_name, email, imap_host, "
      "imap_port, imap_security, imap_user, smtp_host, smtp_port, "
      "smtp_security, smtp_user, allow_insecure_ssl) "
      "VALUES (:id, (SELECT COALESCE(MAX(position), 0) + 1 FROM accounts), "
      ":full_name, :email, :imap_host, :imap_port, :imap_security, :imap_user, "
      ":smtp_host, :smtp_port, :smtp_security, :smtp_user, :allow_insecure) "
      "ON CONFLICT(id) DO UPDATE SET full_name = excluded.full_name, "
      "email = excluded.email, imap_host = excluded.imap_host, "
      "imap_port = excluded.imap_port, imap_security = excluded.imap_security, "
      "imap_user = excluded.imap_user, smtp_host = excluded.smtp_host, "
      "smtp_port = excluded.smtp_port, smtp_security = excluded.smtp_security, "
      "smtp_user = excluded.smtp_user, "
      "allow_insecure_ssl = excluded.allow_insecure_ssl"));
  query.bindValue(QStringLiteral(":id"), account.id);
  query.bindValue(QStringLiteral(":full_name"), account.full_name);
  query.bindValue(QStringLiteral(":email"), account.email);
  query.bindValue(QStringLiteral(":imap_host"), account.imap_addr);
  query.bindValue(QStringLiteral(":imap_port"), account.imap_port);
  query.bindValue(QStringLiteral(":imap_security"),
                  static_cast<int>(account.imap_security));
  query.bindValue(QStringLiteral(":imap_user"), account.imap_user_name);
  query.bindValue(QStringLiteral(":smtp_host"), account.smtp_addr);
  query.bindValue(QStringLiteral(":smtp_port"), account.smtp_port);
  query.bindValue(QStringLiteral(":smtp_security"),
                  static_cast<int>(account.smtp_security));
  query.bindValue(QStringLiteral(":smtp_user"), account.smtp_user_name);
  query.bindValue(QStringLiteral(":allow_insecure"),
                  account.imap_allow_unsafe_ssl ? 1 : 0);
  if (!query.exec()) {
    message = tr("could not save the account: %1").arg(query.lastError().text());
    return false;
  }
  return true;
}

bool LocalAccountStore::Remove(const QString& id, QString* error) const {
  QString ignored;
  QString& message = error != nullptr ? *error : ignored;
  message.clear();

  Connection connection(database_path_);
  if (!connection.error().isEmpty()) {
    message = tr("could not remove the account: %1").arg(connection.error());
    return false;
  }
  QSqlQuery query(connection.database());
  query.prepare(QStringLiteral("DELETE FROM accounts WHERE id = ?"));
  query.addBindValue(id);
  if (!query.exec()) {
    message = tr("could not remove the account: %1").arg(query.lastError().text());
    return false;
  }

  // Both passwords; a failure leaves an orphan secret, not a broken account.
  GError* gerror = nullptr;
  const QByteArray id_bytes = id.toUtf8();
  secret_password_clear_sync(PasswordSchema(), nullptr, &gerror, "account-id",
                             id_bytes.constData(), nullptr);
  const QString clear_error = TakeError(gerror);
  if (!clear_error.isEmpty()) {
    qWarning().noquote() << "Could not remove the passwords of" << id
                         << "from the keyring:" << clear_error;
  }
  return true;
}

}  // namespace utils
}  // namespace mail
}  // namespace gxde
