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

#include <atomic>
#include <vector>

#include <QCoreApplication>
#include <QStringList>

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

struct MailsyncLabel {
  QString id;
  QString path;
  QString role;
  QString source;
  int total_messages = 0;
  std::vector<MailsyncMessage> messages;
};

struct MailsyncContact {
  QString name;
  QString email;
  // How often mail was exchanged with the address; ranks suggestions.
  int refs = 0;
};

struct MailsyncBody {
  QString message_id;
  QString subject;
  QString from;
  QString body;
  bool is_plaintext = false;
};

struct MailsyncAddress {
  QString name;
  QString email;
};

// A message to send.
struct MailsyncOutgoing {
  std::vector<MailsyncAddress> to;
  std::vector<MailsyncAddress> cc;
  std::vector<MailsyncAddress> bcc;
  QString subject;
  QString html;
  // Local paths of the files to attach.
  QStringList attachments;
};

// What signing in to an account's servers gave.
struct MailsyncTestResult {
  bool ok = false;
  // "imap" or "smtp": the server that failed.
  QString service;
  // MailCore's error name, e.g. "ErrorAuthentication".
  QString error;
  // Said for the person; see DescribeTestFailure().
  QString message;
  // MailSync's log of the conversation with the servers.
  QString log;
};

class MailsyncHandler {
  Q_DECLARE_TR_FUNCTIONS(MailsyncHandler)

 public:
  explicit MailsyncHandler() = default;

  /**
   * @brief Runs MailSync for one account and returns the messages it reported
   *        in the Inbox.
   * @param account The account to synchronise.
   * @param error   Optional error output.
   * @param cancel  Optional flag; setting it stops waiting for MailSync early.
   * @return Received messages, newest first. Empty when MailSync is
   *         unavailable or the account cannot be synchronised.
   */
  std::vector<MailsyncMessage> FetchReceivedMessages(
      const models::AccountInfo& account, QString* error,
      const std::atomic_bool* cancel = nullptr);

  /**
   * @brief Reads labels and their messages from the MailSync database.
   * @param account The account whose database should be read.
   * @param max_messages_per_label Maximum messages per label; <= 0 means all.
   * @param error Optional error output.
   * @return Labels, each with its newest messages.
   */
  std::vector<MailsyncLabel> FetchLabelsWithMessages(
      const models::AccountInfo& account, int max_messages_per_label,
      QString* error);

  /**
   * @brief Loads one page of messages for a label.
   * @param account The account.
   * @param label The label descriptor.
   * @param offset Number of messages to skip.
   * @param limit Maximum messages to return.
   * @param error Optional error output.
   * @return A page of messages, newest first.
   */
  /**
   * @brief Reads the contacts MailSync collected from the account's mail.
   * @param account The account whose database should be read.
   * @param limit The most contacts to return, the most used first.
   * @param error Optional error output.
   */
  std::vector<MailsyncContact> FetchContacts(const models::AccountInfo& account,
                                             int limit, QString* error);

  std::vector<MailsyncMessage> FetchMessagesForLabel(
      const models::AccountInfo& account, const MailsyncLabel& label,
      int offset, int limit, QString* error);

  /**
   * @brief Reads a message body from the MailSync cache.
   * @param account The account whose database should be read.
   * @param message_id The message ID.
   * @param error Optional error output.
   * @return The body, or an empty body with @p error set when it is not cached.
   */
  MailsyncBody FetchMessageBody(const models::AccountInfo& account,
                                const QString& message_id, QString* error);

  /**
   * @brief Reads a message body, asking MailSync to fetch it from the server
   *        when it is not in the local cache.
   * @param account The account whose message should be read.
   * @param message_id The message ID.
   * @param timeout_ms Maximum time to wait for MailSync to fetch the body.
   * @param error Optional error output.
   * @return The body, or an empty body with @p error set on failure.
   */
  MailsyncBody FetchMessageBodyOnDemand(const models::AccountInfo& account,
                                        const QString& message_id,
                                        int timeout_ms, QString* error);

  /**
   * @brief Blocking body fetch intended for a background thread.
   * @param account The account.
   * @param message_id The message ID.
   * @param token_url Local OAuth2 token endpoint URL, or empty for password
   *                  accounts.
   * @param timeout_ms Maximum time to wait for MailSync.
   * @param error Optional error output.
   * @return The fetched body, or an empty body with @p error set.
   */
  MailsyncBody FetchMessageBodyBlocking(const models::AccountInfo& account,
                                        const QString& message_id,
                                        const QString& token_url,
                                        int timeout_ms, QString* error);

  /**
   * @brief Sends a message through MailSync, which also files it in the Sent
   *        folder; blocks, so meant for a background thread.
   * @param account The account to send from.
   * @param message The message.
   * @param token_url Local OAuth2 token endpoint URL, or empty for password
   *                  accounts.
   * @param error Set when the message was not sent.
   * @param cancel Optional flag; setting it gives up on a message not yet
   *               handed to the server.
   * @return Whether the server took the message.
   */
  bool SendMessageBlocking(const models::AccountInfo& account,
                           const MailsyncOutgoing& message,
                           const QString& token_url, QString* error,
                           const std::atomic_bool* cancel = nullptr);

  /**
   * @brief Signs in to an account's IMAP and SMTP servers, as a check of its
   *        settings before it is saved; blocks for up to a minute or so.
   *
   * MailSync runs on a scratch data directory, so this touches no account's
   * data.
   */
  MailsyncTestResult TestAccountBlocking(const models::AccountInfo& account);

  /**
   * @brief Converts a cached HTML body to plain text for terminal display.
   */
  static QString BodyAsPlainText(const MailsyncBody& body);

  /**
   * @brief Locates the mailsync executable.
   * @return The executable path, or an empty string when it cannot be found.
   */
  static QString FindMailsyncBinary();

  /**
   * @brief Deletes everything MailSync keeps for an account: its database
   *        of mail, the cached bodies and attachments, its log.
   */
  static void RemoveAccountData(const models::AccountInfo& account);
};

}  // namespace utils
}  // namespace mail
}  // namespace gxde

#endif  // SRC_UTILS_MAILSYNC_HANDLER_MAILSYNC_HANDLER_H_
