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

#ifndef SRC_UTILS_EXPOSURE_WATCHER_EXPOSURE_WATCHER_H_
#define SRC_UTILS_EXPOSURE_WATCHER_EXPOSURE_WATCHER_H_

#include <QObject>
#include <QPointer>
#include <QWindow>

namespace gxde {
namespace mail {
namespace utils {

/**
 * @brief Signals when a window is exposed again after it was out of sight.
 *
 * QML has no way to see a window's exposure.  On Wayland a minimized window
 * keeps its visibility, as the compositor never says it is minimized, but
 * it stops being exposed once the compositor stops asking it for frames.
 */
class ExposureWatcher : public QObject {
  Q_OBJECT

  Q_PROPERTY(QWindow* window READ window WRITE setWindow NOTIFY windowChanged)

 public:
  explicit ExposureWatcher(QObject* parent = nullptr);

  QWindow* window() const;
  void setWindow(QWindow* window);

 signals:
  void windowChanged();
  // The window is exposed again, having been exposed before and then not.
  void reexposed();

 protected:
  bool eventFilter(QObject* watched, QEvent* event) override;

 private:
  QPointer<QWindow> window_;
  bool exposed_ = false;
  bool was_exposed_ = false;
};

}  // namespace utils
}  // namespace mail
}  // namespace gxde

#endif  // SRC_UTILS_EXPOSURE_WATCHER_EXPOSURE_WATCHER_H_
