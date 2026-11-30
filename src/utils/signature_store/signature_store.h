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
 * Stores the email signature.
 */

#ifndef SRC_UTILS_SIGNATURE_STORE_SIGNATURE_STORE_H_
#define SRC_UTILS_SIGNATURE_STORE_SIGNATURE_STORE_H_

#include <QCoreApplication>
#include <QHash>
#include <QList>
#include <QString>

namespace gxde {
namespace mail {
namespace utils {

struct Signature {
  QString id;
  QString name;
  QString html;
};

/**
 * @brief Which signature an account puts under new messages and under
 *        replies and forwards.
 */
struct SignatureDefaults {
  QString new_message;
  QString reply;
};

/**
 * @brief The signatures, kept in signatures.json in the application data
 *        directory, with their images beside it.
 */
struct SignatureStore {
  Q_DECLARE_TR_FUNCTIONS(SignatureStore)

 public:
  static QString FilePath();
  static QString ImageDirectory();
  static bool IsSignatureImage(const QString& path);

  bool Load(QString* error);
  bool Save(QString* error) const;

  /**
   * @brief Copies the image at @p path into ImageDirectory().
   * @return The file URL of the copy, or empty with @p error set.
   */
  static QString ImportImage(const QString& path, QString* error);

  QList<Signature> signatures;
  QHash<QString, SignatureDefaults> defaults;
};

}  // namespace utils
}  // namespace mail
}  // namespace gxde

#endif  // SRC_UTILS_SIGNATURE_STORE_SIGNATURE_STORE_H_
