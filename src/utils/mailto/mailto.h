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
 * Reads mailto: links, which GXDE Mail opens as the default mail program.
 */

#ifndef SRC_UTILS_MAILTO_MAILTO_H_
#define SRC_UTILS_MAILTO_MAILTO_H_

#include <QString>
#include <QVariantMap>

namespace gxde {
namespace mail {
namespace utils {

/**
 * @brief Whether @p argument is a mailto: link.
 */
bool IsMailto(const QString& argument);

/**
 * @brief The message a mailto: link (RFC 6068) asks to write.
 *
 * @return "to", "cc" and "bcc", lists of {"name", "email"}; "subject" and
 *         "body", plain text.  Other header fields are left out.
 */
QVariantMap ParseMailto(const QString& link);

}  // namespace utils
}  // namespace mail
}  // namespace gxde

#endif  // SRC_UTILS_MAILTO_MAILTO_H_
