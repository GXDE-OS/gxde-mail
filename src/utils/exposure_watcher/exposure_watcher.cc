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
 * Tells QML when a window comes back into sight.
 */

#include "src/utils/exposure_watcher/exposure_watcher.h"

#include <QEvent>

namespace gxde {
namespace mail {
namespace utils {

ExposureWatcher::ExposureWatcher(QObject* parent) : QObject(parent) {}

QWindow* ExposureWatcher::window() const { return window_; }

void ExposureWatcher::setWindow(QWindow* window) {
  if (window_ == window) {
    return;
  }
  if (window_) {
    window_->removeEventFilter(this);
  }
  window_ = window;
  exposed_ = window_ && window_->isExposed();
  was_exposed_ = exposed_;
  if (window_) {
    window_->installEventFilter(this);
  }
  emit windowChanged();
}

bool ExposureWatcher::eventFilter(QObject* watched, QEvent* event) {
  // Qt updates isExposed() before it sends the event.
  if (watched == window_ && event->type() == QEvent::Expose) {
    const bool exposed = window_->isExposed();
    const bool again = exposed && !exposed_ && was_exposed_;
    exposed_ = exposed;
    was_exposed_ = was_exposed_ || exposed;
    if (again) {
      emit reexposed();
    }
  }
  return QObject::eventFilter(watched, event);
}

}  // namespace utils
}  // namespace mail
}  // namespace gxde
