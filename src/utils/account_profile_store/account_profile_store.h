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
 * How an account is shown in GXDE Mail: a name and a picture of the user's
 * choosing, which only GXDE Mail shows.
 */

#ifndef SRC_UTILS_ACCOUNT_PROFILE_STORE_ACCOUNT_PROFILE_STORE_H_
#define SRC_UTILS_ACCOUNT_PROFILE_STORE_ACCOUNT_PROFILE_STORE_H_

#include <QCoreApplication>
#include <QHash>
#include <QString>

namespace gxde {
namespace mail {
namespace utils {

struct AccountProfile {
  // Empty for the account's own name.
  QString display_name;
  // The picture's file in AvatarDirectory(), or empty for the letter.
  QString avatar;
};

/**
 * @brief The accounts' profiles, kept by account ID in profiles.json in the
 *        application data directory, with their pictures beside it.
 */
struct AccountProfileStore {
  Q_DECLARE_TR_FUNCTIONS(AccountProfileStore)

 public:
  static QString FilePath();
  static QString AvatarDirectory();
  // The picture's path, or empty when the account has none.
  static QString AvatarPath(const AccountProfile& profile);

  bool Load(QString* error);
  bool Save(QString* error) const;

  /**
   * @brief Makes the picture of the account @p id from the image at @p path:
   *        its middle square, round, 256 pixels across.  Not saved yet.
   */
  bool SetAvatar(const QString& id, const QString& path, QString* error);

  /**
   * @brief The user's picture on this computer, as the accounts' pictures
   *        are, for the accounts without one of their own: its file URL, or
   *        empty when the user has none.  Made again when the picture
   *        changes.
   */
  static QString SystemAvatar();

  QHash<QString, AccountProfile> profiles;
};

}  // namespace utils
}  // namespace mail
}  // namespace gxde

#endif  // SRC_UTILS_ACCOUNT_PROFILE_STORE_ACCOUNT_PROFILE_STORE_H_
