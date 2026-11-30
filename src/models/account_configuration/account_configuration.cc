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
 * The account model holder.
 */

#include "src/models/account_configuration/account_configuration.h"

namespace gxde {
namespace mail {
namespace models {

AccountConfiguration::AccountConfiguration(AccountInfo account_info) {
  this->account_info_ = account_info;
}

AccountInfo AccountConfiguration::GetAccountInfo() {
  return this->account_info_;
}

}  // namespace models
}  // namespace mail
}  // namespace gxde
