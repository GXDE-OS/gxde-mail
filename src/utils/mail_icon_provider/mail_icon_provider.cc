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

#include <QColor>
#include <QDebug>
#include <QFile>
#include <QPainter>
#include <QRegularExpression>
#include <QSvgRenderer>
#include <QUrlQuery>

#include "src/utils/mail_icon_provider/mail_icon_provider.h"

namespace gxde {
namespace mail {
namespace utils {
namespace {

// The grid the icons are drawn on.
constexpr int kGridSize = 24;

}  // namespace

MailIconProvider::MailIconProvider()
    : QQuickImageProvider(QQuickImageProvider::Image) {}

QImage MailIconProvider::requestImage(const QString& id, QSize* size,
                                      const QSize& requested_size) {
  const QString name = id.section(u'?', 0, 0);
  const QUrlQuery query(id.section(u'?', 1));
  *size = QSize(kGridSize, kGridSize);

  // Only plain names: nothing outside the icon directory.
  static const QRegularExpression valid_name(QStringLiteral("^[a-z0-9_]+$"));
  QFile file(QStringLiteral(":/icons/tabler/%1.svg").arg(name));
  if (!valid_name.match(name).hasMatch() || !file.open(QIODevice::ReadOnly)) {
    qWarning().noquote() << "No mail icon" << name;
    return {};
  }
  QString svg = QString::fromUtf8(file.readAll());

  QColor color = QColor::fromString(
      query.queryItemValue(QStringLiteral("color"), QUrl::FullyDecoded));
  if (!color.isValid()) {
    color = Qt::black;
  }
  // SVG colors have no alpha; it goes in the opacity of the lines and fills.
  const QString paint =
      QStringLiteral(R"("%1" stroke-opacity="%2" fill-opacity="%2")")
          .arg(color.name(QColor::HexRgb))
          .arg(color.alphaF());
  svg.replace(QStringLiteral(R"(stroke="currentColor")"),
              QStringLiteral("stroke=") + paint);
  svg.replace(QStringLiteral(R"(fill="currentColor")"),
              QStringLiteral("fill=") + paint);

  bool has_stroke = false;
  const double stroke =
      query.queryItemValue(QStringLiteral("stroke")).toDouble(&has_stroke);
  if (has_stroke && stroke > 0) {
    svg.replace(QStringLiteral(R"(stroke-width="2")"),
                QStringLiteral(R"(stroke-width="%1")").arg(stroke));
  }

  const QSize target = requested_size.isValid() && !requested_size.isEmpty()
                           ? requested_size
                           : *size;
  QImage image(target, QImage::Format_ARGB32_Premultiplied);
  image.fill(Qt::transparent);
  QSvgRenderer renderer(svg.toUtf8());
  QPainter painter(&image);
  painter.setRenderHint(QPainter::Antialiasing);
  renderer.render(&painter);
  return image;
}

}  // namespace utils
}  // namespace mail
}  // namespace gxde
