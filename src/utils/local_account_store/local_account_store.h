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

#ifndef SRC_UTILS_LOCAL_ACCOUNT_STORE_LOCAL_ACCOUNT_STORE_H_
#define SRC_UTILS_LOCAL_ACCOUNT_STORE_LOCAL_ACCOUNT_STORE_H_

#include <vector>

#include <QCoreApplication>
#include <QString>

#include "src/models/account_configuration/account_info.h"

namespace gxde {
namespace mail {
namespace utils {

/**
 * @brief Keeps the IMAP and SMTP accounts added in GXDE Mail.
 */
class LocalAccountStore {
  Q_DECLARE_TR_FUNCTIONS(LocalAccountStore)

 public:
  LocalAccountStore();

  /**
   * @brief Reads the accounts, in the order they were added.
   * @param with_passwords Also reads the passwords from the keyring.
   * @param error Optional error output.
   */
  std::vector<models::AccountInfo> Load(bool with_passwords,
                                        QString* error) const;

  /**
   * @brief Adds an account, or updates the one with its ID.
   *
   * An empty imap_password or smtp_password keeps the one in the keyring.
   * @return Whether the account and its passwords were stored.
   */
  bool Save(const models::AccountInfo& account, QString* error) const;

  /**
   * @brief Removes an account and its passwords.
   */
  bool Remove(const QString& id, QString* error) const;

  /**
   * @brief A new ID for an account; MailSync keeps its data under it.
   */
  static QString NewId();

 private:
  QString database_path_;
};

}  // namespace utils
}  // namespace mail
}  // namespace gxde

#endif  // SRC_UTILS_LOCAL_ACCOUNT_STORE_LOCAL_ACCOUNT_STORE_H_
