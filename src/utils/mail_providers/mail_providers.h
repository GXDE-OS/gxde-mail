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
 * The IMAP and SMTP servers of common mail providers, to fill in the settings
 * of a new account from its address.
 */

#ifndef SRC_UTILS_MAIL_PROVIDERS_MAIL_PROVIDERS_H_
#define SRC_UTILS_MAIL_PROVIDERS_MAIL_PROVIDERS_H_

#include <optional>

#include <QString>
#include <QStringList>

namespace gxde {
namespace mail {
namespace utils {

struct MailServer {
  QString host;
  int port = 0;
  // As models::ImapSecurity and SmtpSecurity: 0 SSL/TLS, 1 STARTTLS, 2 none.
  int security = 0;
};

struct MailProvider {
  enum class Hint {
    kNone,
    kAppPassword,
    kOnlineAccounts,
  };

  MailServer imap;
  MailServer smtp;
  Hint hint = Hint::kNone;
};

/**
 * @brief Looks up the servers of the provider of a mail domain.
 */
class MailProviders {
 public:
  static std::optional<MailProvider> ForDomain(const QString& domain);
  static std::optional<MailProvider> ForMxHosts(const QStringList& hosts);
  static MailProvider Guess(const QString& domain);
};

}  // namespace utils
}  // namespace mail
}  // namespace gxde

#endif  // SRC_UTILS_MAIL_PROVIDERS_MAIL_PROVIDERS_H_
