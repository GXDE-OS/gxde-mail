/* Copyright (C) 2026 CharOfString <root@charofstring.cc>
 *
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, version 3.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 * FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
 * details.
 *
 * You should have received a copy of the GNU General Public License along with
 * this program. If not, see <https://www.gnu.org/licenses/>.
 * -----------------------------------------------------------------------------
 * Runs MailSync and reads the messages it reports.
 */

#ifndef SRC_UTILS_MAILSYNC_HANDLER_MAILSYNC_HANDLER_H_
#define SRC_UTILS_MAILSYNC_HANDLER_MAILSYNC_HANDLER_H_

#include <vector>

#include "src/models/account_configuration/account_info.h"

namespace gxde {
namespace mail {
namespace utils {

struct MailsyncMessage {
  QString id;
  QString from;
  QString subject;
  qint64 date = 0;
};

class MailsyncHandler {
 public:
  explicit MailsyncHandler() = default;

  /**
   * @brief Runs MailSync for one account and returns the messages it reported
   *        in the Inbox.
   * @param account The account to synchronise.
   * @param error   Optional error output.
   * @return Received messages, newest first. Empty when MailSync is
   *         unavailable or the account cannot be synchronised.
   */
  std::vector<MailsyncMessage> FetchReceivedMessages(
      const models::AccountInfo& account, QString* error);

  /**
   * @brief Locates the mailsync executable.
   * @return The executable path, or an empty string when it cannot be found.
   */
  static QString FindMailsyncBinary();
};

}  // namespace utils
}  // namespace mail
}  // namespace gxde

#endif  // SRC_UTILS_MAILSYNC_HANDLER_MAILSYNC_HANDLER_H_
