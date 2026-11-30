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
 * What GXDE Mail and its sync daemon share: their names on the session bus,
 * and whether the daemon receives mail in the background.
 */

#ifndef SRC_UTILS_BACKGROUND_SYNC_BACKGROUND_SYNC_H_
#define SRC_UTILS_BACKGROUND_SYNC_BACKGROUND_SYNC_H_

#include <QCoreApplication>
#include <QString>

namespace gxde {
namespace mail {
namespace utils {

// The sync daemon, gxde_mail_daemon.
inline constexpr char kDaemonService[] = "org.gxde.Mail.Daemon";
inline constexpr char kDaemonPath[] = "/org/gxde/Mail/Daemon";
inline constexpr char kDaemonInterface[] = "org.gxde.Mail.Daemon";
// The mail window, gxde_mail.
inline constexpr char kAppService[] = "org.gxde.Mail";
inline constexpr char kAppPath[] = "/org/gxde/Mail";
inline constexpr char kAppInterface[] = "org.gxde.Mail";

// Both programs go by this name, so that they find the same accounts, mail
// and settings under ~/.local/share and ~/.config.
inline constexpr char kApplicationName[] = "gxde_mail";

/**
 * @brief Whether the sync daemon keeps receiving mail, and telling of new
 *        messages, while the mail window is closed.
 *
 * When it does, it starts at login.  When it does not, the mail window starts
 * it, and it quits with the window.
 */
class BackgroundSync {
  Q_DECLARE_TR_FUNCTIONS(BackgroundSync)

 public:
  // On unless turned off.
  static bool IsEnabled();

  /**
   * @brief Saves the setting, and writes the autostart entry to match.
   * @return Whether both were written; @p error tells otherwise.
   */
  static bool SetEnabled(bool enabled, QString* error);

  /**
   * @brief Writes the autostart entry for the setting, unless it is there
   *        already, e.g. on the first start, or after the program moved.
   */
  static void UpdateAutostart();

  /**
   * @brief The daemon program: next to the running one, else on the PATH.
   */
  static QString DaemonProgram();

  /**
   * @brief The mail window program: next to the running one, else on the PATH.
   */
  static QString AppProgram();
};

}  // namespace utils
}  // namespace mail
}  // namespace gxde

#endif  // SRC_UTILS_BACKGROUND_SYNC_BACKGROUND_SYNC_H_
