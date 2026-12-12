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
 * Starts the answer to a message: a reply, a reply to all, or a forward.
 */

#ifndef SRC_UTILS_MESSAGE_RESPONSE_MESSAGE_RESPONSE_H_
#define SRC_UTILS_MESSAGE_RESPONSE_MESSAGE_RESPONSE_H_

#include <QString>
#include <QVariantMap>

#include "src/utils/mailsync_handler/mailsync_handler.h"

namespace gxde {
namespace mail {
namespace utils {

enum class ResponseKind { kReply, kReplyAll, kForward };

/**
 * @brief The message that answers @p original, for the person to go on with.
 *
 * A reply goes to the Reply-To address of the original, or to its sender; to
 * all, also to its other recipients.  Replying to a message of one's own goes
 * on writing to its recipients.
 *
 * @param own_email The address of the account answering, which is left out of
 *        the recipients.
 * @return "to", "cc" and "bcc", lists of {"name", "email"}; "subject";
 *         "quoteHtml", the original as it goes under the answer (empty when
 *         its body is not there), and "inlineImages", those it shows;
 *         "attachments", the paths of the files a forward passes on, and
 *         "missingAttachments", how many are not on this computer;
 *         "replyToMessageId" or "forwardedMessageId".
 */
QVariantMap BuildResponse(const MailsyncBody& original, ResponseKind kind,
                          const QString& own_email);

/**
 * @brief Puts "quoteHtml" of BuildResponse() under the message @p html, a
 *        document as MessageEditor::html() gives it.
 */
QString AppendQuote(const QString& html, const QString& quote_html);

/**
 * @brief "quoteHtml" of BuildResponse() as a page of its own, to show it.
 */
QString QuotePage(const QString& quote_html);

}  // namespace utils
}  // namespace mail
}  // namespace gxde

#endif  // SRC_UTILS_MESSAGE_RESPONSE_MESSAGE_RESPONSE_H_
