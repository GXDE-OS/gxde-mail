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

#ifndef SRC_UTILS_QUIT_WATCHER_QUIT_WATCHER_H_
#define SRC_UTILS_QUIT_WATCHER_QUIT_WATCHER_H_

#include <QObject>

namespace gxde {
namespace mail {
namespace utils {

/**
 * @brief Tells whether the application is quitting.
 *
 * Qt quits by closing every window first, and gives up when one refuses.  The
 * main window refuses a close to hide in the tray instead; this lets it tell
 * the close of a quit, whoever asked for it (Qt.quit() from a menu, the
 * session ending), from the person closing the window.
 */
class QuitWatcher : public QObject {
  Q_OBJECT

  Q_PROPERTY(bool quitting READ quitting NOTIFY quittingChanged)

 public:
  explicit QuitWatcher(QObject* parent = nullptr);

  bool quitting() const;

 signals:
  void quittingChanged();

 protected:
  bool eventFilter(QObject* watched, QEvent* event) override;

 private:
  bool quitting_ = false;
};

}  // namespace utils
}  // namespace mail
}  // namespace gxde

#endif  // SRC_UTILS_QUIT_WATCHER_QUIT_WATCHER_H_
