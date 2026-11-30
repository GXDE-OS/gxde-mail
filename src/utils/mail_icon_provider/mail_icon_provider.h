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
 * Draws the line icons of GXDE Mail in the color asked for.
 */

#ifndef SRC_UTILS_MAIL_ICON_PROVIDER_MAIL_ICON_PROVIDER_H_
#define SRC_UTILS_MAIL_ICON_PROVIDER_MAIL_ICON_PROVIDER_H_

#include <QImage>
#include <QQuickImageProvider>
#include <QSize>
#include <QString>

namespace gxde {
namespace mail {
namespace utils {

/**
 * @brief Serves image://mailicon/<name>?color=<color>&stroke=<width>.
 *
 * <name> is an icon in :/icons/tabler. Those draw with currentColor, which
 * becomes <color> (any color QColor reads, alpha included); <width> is the
 * line width on the 24 px grid of the icons, 2 when not given.  The image is
 * drawn at the requested size, so it stays sharp at any scale.
 */
class MailIconProvider : public QQuickImageProvider {
 public:
  MailIconProvider();

  QImage requestImage(const QString& id, QSize* size,
                      const QSize& requested_size) override;
};

}  // namespace utils
}  // namespace mail
}  // namespace gxde

#endif  // SRC_UTILS_MAIL_ICON_PROVIDER_MAIL_ICON_PROVIDER_H_
