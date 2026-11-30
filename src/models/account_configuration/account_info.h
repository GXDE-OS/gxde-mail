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
 * The account information struct.
 */

#ifndef SRC_MODELS_ACCOUNT_CONFIGURATION_ACCOUNT_INFO_H_
#define SRC_MODELS_ACCOUNT_CONFIGURATION_ACCOUNT_INFO_H_

#define IMAP_PORT_993 993;
#define IMAP_PORT_143 143;
#define SMTP_PORT_25 25;
#define SMTP_PORT_465 465;
#define SMTP_PORT_587 587;

#include <QString>

namespace gxde {
namespace mail {
namespace models {

enum class AccountProvider {
  kLocal = 0,
  kGnomeOnlineAccountDaemon = 1
};

enum class ImapSecurity {
  kSslTls = 0,
  kStarttls = 1,
  // Unencrypted, for servers on the local network.
  kNone = 2
};

enum class SmtpSecurity {
  kSslTls = 0,
  kStarttls = 1,
  kNone = 2
};

enum class AuthType {
  kPasswordAuth = 0,
  kOauth2Auth = 1
};

struct AccountInfo {
  QString id;
  AccountProvider account_provider;
  QString provider_type;
  QString account_path;
  QString full_name;
  QString email;
  QString password;
  QString imap_addr;
  int imap_port;
  ImapSecurity imap_security;
  bool imap_allow_unsafe_ssl;
  AuthType imap_auth_type;
  QString imap_user_name;
  QString imap_password;
  QString smtp_addr;
  int smtp_port;
  SmtpSecurity smtp_security;
  bool smtp_allow_unsafe_ssl;
  AuthType smtp_auth_type;
  QString smtp_user_name;
  QString smtp_password;
};

}  // namespace models
}  // namespace mail
}  // namespace gxde

#endif  // SRC_MODELS_ACCOUNT_CONFIGURATION_ACCOUNT_INFO_H_
