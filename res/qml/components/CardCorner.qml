/*
 * Copyright (C) 2026 CharOfString <root@charofstring.cc>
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
 * Sidebar tint's corner.
 */

import QtQuick
import QtQuick.Shapes

Shape {
  id: corner

  property real radius: MailStyle.cardRadius
  property color color: MailStyle.sideBar

  // The arc runs this far inside the card's, so the card's antialiased edge
  // lies over the side bar's colour rather than over the picture.
  readonly property real inset: 1
  readonly property real arcRadius: radius - inset

  width: radius
  height: radius
  visible: radius > 0

  // Drawn for the top left corner; the top right one, right to left, is its
  // mirror image.
  transform: Scale {
    origin.x: corner.width / 2
    xScale: corner.LayoutMirroring.enabled ? -1 : 1
  }

  ShapePath {
    fillColor: corner.color
    strokeWidth: -1

    startX: 0
    startY: 0

    PathLine { x: corner.radius; y: 0 }
    PathLine { x: corner.radius; y: corner.inset }
    PathArc {
      x: corner.inset
      y: corner.radius
      radiusX: corner.arcRadius
      radiusY: corner.arcRadius
      direction: PathArc.Counterclockwise
    }
    PathLine { x: 0; y: corner.radius }
    PathLine { x: 0; y: 0 }
  }
}
