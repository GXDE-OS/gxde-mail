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
 * Runs MailSync and reads the messages it reports.
 */

#ifndef SRC_UTILS_MAILSYNC_HANDLER_MAILSYNC_HANDLER_H_
#define SRC_UTILS_MAILSYNC_HANDLER_MAILSYNC_HANDLER_H_

#include <QCoreApplication>
#include <QJsonObject>
#include <QList>
#include <QStringList>
#include <QUrl>

#include <atomic>
#include <memory>
#include <vector>

#include "src/models/account_configuration/account_info.h"

namespace gxde {
namespace mail {
namespace utils {

struct MailsyncMessage {
  QString id;
  QString from;
  QString to;
  QString cc;
  QString bcc;
  QString subject;
  qint64 date = 0;
  bool has_attachments = false;
  // Gmail's labels on it, as X-GM-LABELS has them: the paths of the user's
  // labels, and \Inbox, \Important and the like.
  QStringList labels;
  // The IDs of the folders it is in.
  QStringList folder_ids;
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

struct MailsyncAddress {
  QString name;
  QString email;
};

struct MailsyncInlineImage {
  QString content_id;
  QString path;
  QByteArray mime_type;
};

struct MailsyncAttachment {
  QString id;
  QString filename;
  QString content_type;
  qint64 size = 0;
  QString path;
};

struct MailsyncBody {
  QString message_id;
  QString subject;
  QString from;
  QString to;
  QString cc;
  QString bcc;
  // The addresses above one by one, for answering the message.
  std::vector<MailsyncAddress> from_addresses;
  std::vector<MailsyncAddress> to_addresses;
  std::vector<MailsyncAddress> cc_addresses;
  // Where its sender wants replies, when not at the From address.
  std::vector<MailsyncAddress> reply_to_addresses;
  // Its Message-ID, without the angle brackets; empty when it has none.
  QString header_message_id;
  // Seconds since the epoch.
  qint64 date = 0;
  QString body;
  bool is_plaintext = false;
  QList<MailsyncInlineImage> inline_images;
  QList<MailsyncAttachment> attachments;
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
  // The images html refers to by cid:, those of a message it quotes.
  QList<MailsyncInlineImage> inline_images;
  // The Message-ID of the message this one replies to, or forwards.
  QString reply_to_message_id;
  QString forwarded_message_id;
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
   * @brief Reads labels and their messages from the MailSync database.
   * @param account The account whose database should be read.
   * @param max_messages_per_label Maximum messages per label; <= 0 means all.
   * @param error Optional error output.
   * @return Labels, each with its newest messages.
   */
  std::vector<MailsyncLabel> FetchLabelsWithMessages(
      const models::AccountInfo& account, int max_messages_per_label,
      QString* error, const QString& active_label_id = {},
      int active_label_limit = 0);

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
   * @brief Signs in to an account's IMAP and SMTP servers, as a check of its
   *        settings before it is saved; blocks for up to a minute or so.
   *
   * MailSync runs on a scratch data directory, so this touches no account's
   * data.
   */
  MailsyncTestResult TestAccountBlocking(
      const models::AccountInfo& account,
      std::shared_ptr<std::atomic_bool> cancel = nullptr);

  /**
   * @brief The account as MailSync reads it on its standard input.
   */
  static QString AccountJson(const models::AccountInfo& account);

  /**
   * @brief Creates the account's MailSync data directory.
   * @return Its path, or an empty string when it cannot be created.
   */
  static QString DataDirectory(const models::AccountInfo& account);

  /**
   * @brief A link to @p binary whose path contains "mailspring", as release
   *        builds of MailSync refuse to run otherwise; @p binary itself when
   *        the link cannot be made.
   */
  static QString LaunchableBinary(const QString& binary,
                                  const QString& config_dir);

  /**
   * @brief Why MailSync cannot sign in to the account, e.g. no password in the
   *        keyring; empty when it has what it needs.
   */
  static QString CredentialsError(const models::AccountInfo& account);

  /**
   * @brief Says an error MailSync reported, a MailCore error name such as
   *        "ErrorAuthentication" or a message of its own, for the person.
   */
  static QString DescribeSyncError(const QString& service,
                                   const QString& error);

  /**
   * @brief Says the error MailSync recorded on a failed send task.
   */
  static QString DescribeTaskError(const QJsonObject& error);

  /**
   * @brief Builds the SendDraftTask for a message, to queue with MailSync.
   *
   * The attachments are copied into the MailSync files directory, where the
   * task reads them; remove @p staged_dirs once the task is done.
   * @return The task, whose "id" names it; empty with @p error set when an
   *         attachment cannot be read.
   */
  static QJsonObject BuildSendTask(const models::AccountInfo& account,
                                   const MailsyncOutgoing& message,
                                   const QString& config_dir,
                                   QStringList* staged_dirs, QString* error);

  /**
   * @brief Converts a cached HTML body to plain text for terminal display.
   */
  static QString BodyAsPlainText(const MailsyncBody& body);
  static QString ResolveInlineImages(const MailsyncBody& body,
                                     const QUrl& reader_url);

  /**
   * @brief Locates the mailsync executable.
   * @return The executable path, or an empty string when it cannot be found.
   */
  static QString FindMailsyncBinary();

  /**
   * @brief Decodes a folder path as IMAP sends it (modified UTF-7, RFC 3501
   *        5.1.3), e.g. "&X1JoYw-" to "归档".
   *
   * MailSync keeps the paths as the server has them. A path that is not valid
   * modified UTF-7 is returned unchanged.
   */
  static QString DecodeFolderPath(const QString& path);

  /**
   * @brief Encodes a folder or label name for IMAP: the reverse of
   *        DecodeFolderPath().
   */
  static QString EncodeFolderPath(const QString& name);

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
