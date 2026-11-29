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
 * Handler for GNOME Online Accounts.
 */

#include <QVariant>
#include <QDBusVariant>
#include <QDBusMessage>
#include <QDBusConnection>
#include <QDBusArgument>
#include <QVariantMap>
#include <QXmlStreamWriter>

#include <vector>

#include "src/utils/goa_account_handler/goa_account_handler.h"
#include "src/utils/misc/misc.h"

namespace gxde {
namespace mail {
namespace utils {
namespace {

constexpr QLatin1StringView kGoaService("org.gnome.OnlineAccounts");
constexpr QLatin1StringView kManagerPath("/org/gnome/OnlineAccounts");
constexpr QLatin1StringView kManagerInterface(
    "org.gnome.OnlineAccounts.Manager");
constexpr QLatin1StringView kAccountInterface(
    "org.gnome.OnlineAccounts.Account");
constexpr QLatin1StringView kMailInterface("org.gnome.OnlineAccounts.Mail");
constexpr QLatin1StringView kOAuth2BasedInterface(
    "org.gnome.OnlineAccounts.OAuth2Based");
constexpr QLatin1StringView kPropertiesInterface(
    "org.freedesktop.DBus.Properties");
constexpr QLatin1StringView kIntrospectableInterface(
    "org.freedesktop.DBus.Introspectable");

constexpr int kDBusTimeoutMs = 5000;
constexpr int kImapSslPort = 993;
constexpr int kImapPort = 143;
constexpr int kSmtpSslPort = 465;
constexpr int kSmtpStarttlsPort = 587;
constexpr int kSmtpPort = 25;

/**
 * @brief Value inside an @c a{sv} reply may or may not be wrapped in
 *        QDBusVariant depending which version of Qt you're using. So no matter
 *        what version you're using, we need to ensure that they are unwrapped.
 * @param value The original value read from Qt D-Bus side.
 * @return The unwrapped value in QVariant.
 */
QVariant EnsureDBusVariantUnwrapped(const QVariant& value) {
  if (value.metaType() == QMetaType::fromType<QDBusVariant>()) {
    return value.value<QDBusVariant>().variant();
  }
  return value;
}

/**
 * @brief Get property from D-Bus.
 * @param bus       The @c QDBusConnection in use.
 * @param path      The D-Bus path.
 * @param interface The D-Bus interface.
 * @return The property read from D-Bus in @c QVariantMap.
 */
QVariantMap GetProperties(const QDBusConnection& bus, const QString& path,
                          QLatin1StringView interface) {
  QDBusMessage call = QDBusMessage::createMethodCall(
      kGoaService, path, kPropertiesInterface, QStringLiteral("GetAll"));
  call << QString(interface);
  const QDBusMessage reply = bus.call(call, QDBus::Block, kDBusTimeoutMs);
  if (reply.type() != QDBusMessage::ReplyMessage ||
      reply.arguments().isEmpty()) {
    return {};
  }

  const auto raw = qdbus_cast<QVariantMap>(reply.arguments().constFirst());
  QVariantMap result_gen;
  for (auto it = raw.cbegin(); it != raw.cend(); ++it) {
    result_gen.insert(it.key(), EnsureDBusVariantUnwrapped(it.value()));
  }
  return result_gen;
}

/**
 * @brief Gets a list of available D-Bus interfaces for a specific bus path.
 * @param bus  The @c QDBusConnection in use.
 * @param path The path to introspect.
 * @return A list of D-Bus interface available.
 */
std::vector<QString> GetInterfaces(const QDBusConnection& bus, const QString& path) {
  QDBusMessage call = QDBusMessage::createMethodCall(
      kGoaService, path, kIntrospectableInterface,
      QStringLiteral("Introspect"));
  const QDBusMessage reply = bus.call(call, QDBus::Block, kDBusTimeoutMs);

  std::vector<QString> result_gen = {};
  if (reply.type() != QDBusMessage::ReplyMessage ||
      reply.arguments().isEmpty()) {
    return result_gen;
  }

  const QString xml = reply.arguments().constFirst().toString();
  QXmlStreamReader reader(xml);
  while (!reader.atEnd()) {
    reader.readNext();
    if (reader.isStartElement() && reader.name() == u"interface") {
      const QString name =
          reader.attributes().value(QStringLiteral("name")).toString();
      if (!name.isEmpty()) {
        result_gen.push_back(name);
      }
    }
  }

  return result_gen;
}

/**
 * @brief Gets the D-Bus paths for GOA accounts.
 * @param bus The @c QDBusConnection in use.
 * @return A list of D-Bus paths for GOA accounts.
 */
std::vector<QDBusObjectPath> GetAccountPaths(const QDBusConnection& bus) {
  QDBusMessage call = QDBusMessage::createMethodCall(
      kGoaService, kManagerPath, kManagerInterface,
      QStringLiteral("GetAccounts"));
  const QDBusMessage reply = bus.call(call, QDBus::Block, kDBusTimeoutMs);

  std::vector<QDBusObjectPath> result_gen = {};
  if (reply.type() != QDBusMessage::ReplyMessage ||
      reply.arguments().isEmpty()) {
    return result_gen;
  }

  return qdbus_cast<std::vector<QDBusObjectPath>>(reply.arguments()
      .constFirst().value<QDBusArgument>());
}

/**
 * @brief Generate a @c gxde::mail::models::AccountInfo based on given
 *        information.
 * @param account_properties The account properties read from D-Bus.
 * @param mail_properties    The mail server properties (outbound + inbound)
 *                           read from D-Bus.
 * @param interfaces         The list of authentication interfaces for the mail
 *                           account.
 * @return A generated @c gxde::mail::models::AccountInfo based on given
 *        information.
 */
models::AccountInfo ToAccountInfo(const QVariantMap& account_properties,
                          const QVariantMap& mail_properties,
                          const std::vector<QString>& interfaces) {
  models::AccountInfo result_gen;
  result_gen.id = account_properties.value(QStringLiteral("Id")).toString()
      .toInt();
  result_gen.account_provider =
      models::AccountProvider::kGnomeOnlineAccountDaemon;
  result_gen.full_name = mail_properties.value(QStringLiteral("Name"))
      .toString();
  result_gen.email = mail_properties.value(QStringLiteral("EmailAddress"))
      .toString();
  result_gen.password.clear();

  const bool imap_use_ssl = mail_properties.value(QStringLiteral("ImapUseSsl"))
      .toBool();
  result_gen.imap_addr =
      mail_properties.value(QStringLiteral("ImapHost")).toString();
  result_gen.imap_port = imap_use_ssl ? kImapSslPort : kImapPort;

  // AccountInfo has no plaintext option, so a non-SSL GOA account is treated
  // as STARTTLS.
  result_gen.imap_security =
      imap_use_ssl ? models::ImapSecurity::kSslTls :
          models::ImapSecurity::kStarttls;
  result_gen.imap_allow_unsafe_ssl =
      mail_properties.value(QStringLiteral("ImapAcceptSslErrors")).toBool();
  const QString oauth_interface_string = kOAuth2BasedInterface.toString();
  const bool oauth2 = Misc::VectorContains(interfaces, oauth_interface_string);
  result_gen.imap_auth_type =
      oauth2 ? models::AuthType::kOauth2Auth : models::AuthType::kPasswordAuth;
  result_gen.imap_user_name =
      mail_properties.value(QStringLiteral("ImapUserName")).toString();
  result_gen.imap_password.clear();

  const bool smtp_use_ssl =
      mail_properties.value(QStringLiteral("SmtpUseSsl")).toBool();
  const bool smtp_use_tls =
      mail_properties.value(QStringLiteral("SmtpUseTls")).toBool();
  result_gen.smtp_addr =
      mail_properties.value(QStringLiteral("SmtpHost")).toString();

  if (smtp_use_ssl) {
    result_gen.smtp_port = kSmtpSslPort;
  } else if (smtp_use_tls) {
    result_gen.smtp_port = kSmtpStarttlsPort;
  } else {
    result_gen.smtp_port = kSmtpPort;
  }

  result_gen.smtp_security =
      smtp_use_ssl ? models::SmtpSecurity::kSslTls :
          models::SmtpSecurity::kStarttls;
  result_gen.smtp_allow_unsafe_ssl =
      mail_properties.value(QStringLiteral("SmtpAcceptSslErrors")).toBool();
  result_gen.smtp_auth_type =
      oauth2 ? models::AuthType::kOauth2Auth : models::AuthType::kPasswordAuth;
  result_gen.smtp_user_name =
      mail_properties.value(QStringLiteral("SmtpUserName")).toString();
  result_gen.smtp_password.clear();
  return result_gen;
}

}  // namespace

std::vector<models::AccountInfo> GoaAccountHandler::FetchGOAAccounts() {
  std::vector<models::AccountInfo> result_gen = {};

  const QDBusConnection bus = QDBusConnection::sessionBus();
  if (!bus.isConnected()) {
    return result_gen;
  }

  const std::vector<QDBusObjectPath> account_paths = GetAccountPaths(bus);
  for (const auto& account_path : account_paths) {
    const QString path = account_path.path();
    const std::vector<QString> interfaces = GetInterfaces(bus, path);
    QString mailInterfaceString = kMailInterface.toString();
    if (!Misc::VectorContains(interfaces, mailInterfaceString)) {
      continue;
    }

    const QVariantMap account_properties =
        GetProperties(bus, path, kAccountInterface);
    if (account_properties.value(QStringLiteral("MailDisabled")).toBool()) {
      continue;
    }

    const QVariantMap mail_properties =
        GetProperties(bus, path, kMailInterface);
    if (mail_properties.isEmpty()) {
      continue;
    }

    result_gen.push_back(ToAccountInfo(account_properties, mail_properties,
        interfaces));
  }

}

}  // namespace utils
}  // namespace mail
}  // namespace gxde
