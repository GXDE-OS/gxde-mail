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
 * Handler for GNOME Online Accounts.
 */

#ifndef SRC_UTILS_GOA_ACCOUNT_HANDLER_GOA_ACCOUNT_HANDLER_H_
#define SRC_UTILS_GOA_ACCOUNT_HANDLER_GOA_ACCOUNT_HANDLER_H_

#include <vector>

#include "src/models/account_configuration/account_info.h"

namespace gxde {
namespace mail {
namespace utils {

class GoaAccountHandler {
 public:
  explicit GoaAccountHandler() = default;

  /**
   * @brief Fetches mail-enabled GNOME Online Accounts.
   * @return The accounts. Passwords are filled in for password-based accounts;
   *         OAuth2 accounts are returned without a password because GOA only
   *         exposes short-lived access tokens for them.
   */
  std::vector<models::AccountInfo> FetchGOAAccounts();

  /**
   * @brief Requests a fresh OAuth2 access token for an account.
   * @param account_path The D-Bus path of the account.
   * @param expires_in   Optional output for the token lifetime in seconds.
   * @return The access token, or an empty string on failure.
   */
  QString FetchOAuth2AccessToken(const QString& account_path,
                                 int* expires_in) const;
};

}  // namespace utils
}  // namespace mail
}  // namespace gxde

#endif  // SRC_UTILS_GOA_ACCOUNT_HANDLER_GOA_ACCOUNT_HANDLER_H_
