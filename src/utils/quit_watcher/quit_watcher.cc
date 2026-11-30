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
 * Tells QML that the application is quitting.
 */

#include "src/utils/quit_watcher/quit_watcher.h"

#include <QCoreApplication>
#include <QEvent>

namespace gxde {
namespace mail {
namespace utils {

QuitWatcher::QuitWatcher(QObject* parent) : QObject(parent) {
  // QCoreApplication::quit() sends the application a Quit event, on which it
  // closes the windows; the filter sees it first.
  QCoreApplication::instance()->installEventFilter(this);
}

bool QuitWatcher::quitting() const { return quitting_; }

bool QuitWatcher::eventFilter(QObject* watched, QEvent* event) {
  if (watched == QCoreApplication::instance() &&
      event->type() == QEvent::Quit && !quitting_) {
    quitting_ = true;
    emit quittingChanged();
  }
  return QObject::eventFilter(watched, event);
}

}  // namespace utils
}  // namespace mail
}  // namespace gxde
