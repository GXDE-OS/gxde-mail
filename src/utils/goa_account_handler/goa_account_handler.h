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
  std::vector<models::AccountInfo> FetchGOAAccounts();
};

}  // namespace utils
}  // namespace mail
}  // namespace gxde

#endif  // SRC_UTILS_GOA_ACCOUNT_HANDLER_GOA_ACCOUNT_HANDLER_H_
