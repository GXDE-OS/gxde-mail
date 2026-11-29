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
 * Smooth wheel scrolling for a Flickable.  Flickable turns each wheel step
 * into a flick, which jumps and coasts.  Here a wheel event only moves a
 * target position, and every frame the view closes a fixed share of the
 * distance to it, the way browsers scroll.  Events of any size or rate, such
 * as the many small ones of a high resolution wheel, blend into one motion.
 * Touchpads report pixel deltas and follow the fingers directly.
 *
 * Lay it over the Flickable as a sibling.  It takes no buttons, so clicks
 * and hovering still reach the items below.
 * -----------------------------------------------------------------------------
 * Contains source code from GXDE AI See.
 */

import QtQuick

MouseArea {
  id: scroller

  required property Flickable flickable
  // Pixels per wheel notch.
  property real step: 120
  // Time constant of the easing in seconds: about 95 % of a step is done
  // after three of them.
  property real smoothing: 0.06

  property real targetY: 0
  // Where the animation last put the view; anything else moved it if it is
  // somewhere else now.
  property real placedY: 0
  // The animation runs and nothing else has moved the view since.
  readonly property bool chasing: chase.running && Math.abs(flickable.contentY - placedY) < 1

  readonly property real minY: flickable.originY - flickable.topMargin
  readonly property real maxY: Math.max(minY, flickable.originY + flickable.contentHeight
                                              + flickable.bottomMargin - flickable.height)

  function clamp(y) {
    return Math.max(minY, Math.min(maxY, y))
  }

  function scrollTo(y) {
    targetY = clamp(y)
    if (Math.abs(targetY - flickable.contentY) < 0.5) {
      chase.stop()
      return
    }
    if (!chase.running)
      placedY = flickable.contentY
    chase.start()
  }

  // Scrolls just enough to show the content rectangle from top to bottom.
  function ensureVisible(top, bottom) {
    const from = chasing ? targetY : flickable.contentY
    if (top < from)
      scrollTo(top)
    else if (bottom > from + flickable.height)
      scrollTo(bottom - flickable.height)
  }

  x: flickable.x
  y: flickable.y
  width: flickable.width
  height: flickable.height
  acceptedButtons: Qt.NoButton

  onWheel: wheel => {
    if (!flickable.interactive || flickable.contentHeight <= flickable.height) {
      wheel.accepted = false
      return
    }

    // Touchpad: move with the fingers.  Only a touchpad gesture has scroll
    // phases; on Wayland a mouse wheel reports a small pixel delta too,
    // which must not be taken for the scroll distance.
    if (wheel.phase !== Qt.NoScrollPhase && wheel.pixelDelta.y !== 0) {
      chase.stop()
      flickable.contentY = clamp(flickable.contentY - wheel.pixelDelta.y)
      return
    }
    if (wheel.angleDelta.y === 0)
      return

    // Mouse wheel: steps add up while the view catches up.
    const from = chasing ? targetY : flickable.contentY
    scrollTo(from - wheel.angleDelta.y / 120 * step)
  }

  FrameAnimation {
    id: chase

    onTriggered: {
      const flickable = scroller.flickable
      // Something else moved the view: let it be.
      if (Math.abs(flickable.contentY - scroller.placedY) >= 1) {
        stop()
        return
      }
      // Content that shrank meanwhile moves the target back in range.
      const target = scroller.clamp(scroller.targetY)
      const distance = target - flickable.contentY
      if (Math.abs(distance) < 0.5) {
        flickable.contentY = target
        scroller.placedY = target
        stop()
        return
      }
      // frameTime is 0 on the first frame; take one vsync then.
      const dt = Math.min(frameTime > 0 ? frameTime : 1 / 60, 0.05)
      flickable.contentY += distance * (1 - Math.exp(-dt / scroller.smoothing))
      scroller.placedY = flickable.contentY
    }
  }

  // A drag on the content or the scroll bar takes over.
  Connections {
    target: scroller.flickable

    function onMovementStarted() {
      chase.stop()
    }
  }
}
