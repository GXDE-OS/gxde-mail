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
 * Unlocks the keyring where GNOME Online Accounts keeps its credentials.
 */

#ifndef SRC_UTILS_KEYRING_UNLOCKER_KEYRING_UNLOCKER_H_
#define SRC_UTILS_KEYRING_UNLOCKER_KEYRING_UNLOCKER_H_

#include <functional>
#include <vector>

#include <QDBusVariant>
#include <QObject>
#include <QString>
#include <QTimer>

namespace gxde {
namespace mail {
namespace utils {

/**
 * @brief Asks the Secret Service (gnome-keyring) to unlock its default
 *        collection, which shows the system's password prompt.
 *
 * GOA reads account credentials from that collection; while it is locked GOA
 * gives no tokens or passwords.
 */
class KeyringUnlocker : public QObject {
  Q_OBJECT

 public:
  explicit KeyringUnlocker(QObject* parent = nullptr);
  ~KeyringUnlocker() override;

  /**
   * @brief Whether the default collection is locked.  False when there is no
   *        Secret Service or no default collection.
   */
  static bool IsLocked();

  /**
   * @brief Calls @p done with whether the default collection is unlocked,
   *        prompting for the password first when it is locked.
   *
   * Calls made while a prompt is open wait for that prompt; @p done is
   * called on this object's thread.
   */
  void EnsureUnlocked(std::function<void(bool unlocked)> done);

 private slots:
  void OnCompleted(bool dismissed, const QDBusVariant& result);

 private:
  void StartPrompt();
  void Finish(bool unlocked);
  void Disconnect();

  std::vector<std::function<void(bool)>> waiters_;
  // The open prompt, or empty.
  QString prompt_path_;
  // Gives up on a prompt nobody answers, e.g. with no prompter installed.
  QTimer timeout_;
};

}  // namespace utils
}  // namespace mail
}  // namespace gxde

#endif  // SRC_UTILS_KEYRING_UNLOCKER_KEYRING_UNLOCKER_H_
