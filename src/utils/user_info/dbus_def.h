/* Copyright (C) 2026 CharOfString <root@charofstring.cc>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 * -----------------------------------------------------------------------------
 * Vendored from Husky-Panel, src/utils/dbus_def.h, its part for
 * user_info.cc
 * (https://github.com/Flake-Shell/Husky-Panel).
 */

#ifndef SRC_UTILS_USER_INFO_DBUS_DEF_H_
#define SRC_UTILS_USER_INFO_DBUS_DEF_H_

// User Info
#define DBUS_ACCOUNTS_SERVICE "org.freedesktop.Accounts"
#define DBUS_ACCOUNTS_USER_INTERFACE "org.freedesktop.Accounts.User"
#define DBUS_DEEPIN_ACCOUNTS_SERVICE "com.deepin.daemon.Accounts"
#define DBUS_DEEPIN_ACCOUNTS_USER_PATH "/com/deepin/daemon/Accounts/User"
#define DBUS_DEEPIN_ACCOUNTS_USER_INTERFACE \
  "com.deepin.daemon.Accounts.User"

#endif  // SRC_UTILS_USER_INFO_DBUS_DEF_H_
