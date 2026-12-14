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

#include "src/utils/message_response/message_response.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QVariantList>

#include <utility>
#include <vector>

namespace gxde {
namespace mail {
namespace utils {
namespace {

constexpr char kContext[] = "MessageResponse";

QString Tr(const char* text) {
  return QCoreApplication::translate(kContext, text);
}

// Collects recipients, each address once.
class Recipients {
 public:
  // Addresses in @p taken are not added, and those added go there.
  explicit Recipients(QSet<QString>* taken) : taken_(taken) {}

  void Add(const std::vector<MailsyncAddress>& addresses) {
    for (const MailsyncAddress& address : addresses) {
      const QString key = address.email.toLower();
      if (taken_->contains(key)) {
        continue;
      }
      taken_->insert(key);
      list_.append(QVariantMap{{QStringLiteral("name"), address.name},
                               {QStringLiteral("email"), address.email}});
    }
  }

  const QVariantList& list() const { return list_; }

 private:
  QSet<QString>* taken_;
  QVariantList list_;
};

// The subject with @p prefix, unless it begins with one in any language that
// matches @p present.
QString PrefixedSubject(const QString& subject, const QString& prefix,
                        const QRegularExpression& present) {
  const QString trimmed = subject.trimmed();
  return present.match(trimmed).hasMatch()
             ? trimmed
             : (prefix + u' ' + trimmed).trimmed();
}

QString ReplySubject(const QString& subject) {
  static const QRegularExpression present(
      QStringLiteral("\\A(re|aw|sv|vs|antw|rv|回复|答复|回覆|答覆|返信|회신|"
                     "ответ|رد)(\\[\\d+\\])?\\s*[:：]"),
      QRegularExpression::CaseInsensitiveOption |
          QRegularExpression::UseUnicodePropertiesOption);
  return PrefixedSubject(subject, QStringLiteral("Re:"), present);
}

QString ForwardSubject(const QString& subject) {
  static const QRegularExpression present(
      QStringLiteral("\\A(fwd?|wg|tr|转发|轉寄|轉發|転送|전달)\\s*[:：]"),
      QRegularExpression::CaseInsensitiveOption |
          QRegularExpression::UseUnicodePropertiesOption);
  return PrefixedSubject(subject, QStringLiteral("Fwd:"), present);
}

QString AddressText(const MailsyncAddress& address) {
  if (address.name.isEmpty() ||
      address.name.compare(address.email, Qt::CaseInsensitive) == 0) {
    return address.email;
  }
  return QStringLiteral("%1 <%2>").arg(address.name, address.email);
}

QString AddressListText(const std::vector<MailsyncAddress>& addresses) {
  QStringList parts;
  for (const MailsyncAddress& address : addresses) {
    parts.append(AddressText(address));
  }
  return parts.join(QStringLiteral(", "));
}

QString DateText(qint64 date) {
  return date > 0 ? QLocale().toString(QDateTime::fromSecsSinceEpoch(date),
                                       QStringLiteral("yyyy-MM-dd ddd HH:mm"))
                  : QString();
}

/**
 * @brief The body as HTML that can stand inside another document.
 *
 * A message is a document of its own: what only a document has goes, its body
 * element becomes a division with the same attributes, and its styles stay.
 */
QString EmbeddableBody(const MailsyncBody& message) {
  if (message.is_plaintext) {
    return QStringLiteral("<div dir=\"auto\" style=\"white-space: pre-wrap;\">") +
           message.body.toHtmlEscaped() + QStringLiteral("</div>");
  }
  static const QRegularExpression document_only(
      QStringLiteral(R"re(<!doctype[^>]*>|<\?xml[^>]*>)re"
                     R"re(|<(script|title)\b[^>]*>.*?</\1\s*>)re"
                     R"re(|</?(?:html|head|meta|link|base)\b)re"
                     R"re((?:[^>"']++|"[^"]*"|'[^']*')*+>)re"
                     R"re(|</body\s*>)re"),
      QRegularExpression::CaseInsensitiveOption |
          QRegularExpression::DotMatchesEverythingOption);
  static const QRegularExpression body_start(
      QStringLiteral(R"re(<body\b((?:[^>"']++|"[^"]*"|'[^']*')*+)>)re"),
      QRegularExpression::CaseInsensitiveOption);
  QString html = message.body;
  html.remove(document_only);
  const QRegularExpressionMatch body = body_start.match(html);
  if (body.hasMatch()) {
    const QString before = html.left(body.capturedStart());
    QString after = html.mid(body.capturedEnd());
    after.remove(body_start);
    html = before + QStringLiteral("<div") + body.captured(1) + u'>' + after +
           QStringLiteral("</div>");
  }
  return html;
}

QString ReplyQuote(const MailsyncBody& original) {
  const QString sender = AddressListText(original.from_addresses);
  QString intro;
  if (!sender.isEmpty() && original.date > 0) {
    // In one go: a name may hold a "%1" of its own.
    intro = Tr("On %1, %2 wrote:").arg(DateText(original.date), sender);
  }
  return (intro.isEmpty() ? QString()
                          : QStringLiteral("<div dir=\"auto\">") +
                                intro.toHtmlEscaped() +
                                QStringLiteral("</div>")) +
         QStringLiteral(
             "<blockquote type=\"cite\" style=\"margin: 8px 0 0 0; "
             "padding-left: 12px; border-left: 2px solid #c8c8c8;\">") +
         EmbeddableBody(original) + QStringLiteral("</blockquote>");
}

QString ForwardQuote(const MailsyncBody& original) {
  QString html = QStringLiteral("<div dir=\"auto\">---------- ") +
                 Tr("Forwarded message").toHtmlEscaped() +
                 QStringLiteral(" ----------<br>");
  // No Bcc: those people were not to be known of.
  const std::vector<std::pair<QString, QString>> headers = {
      {Tr("From:"), AddressListText(original.from_addresses)},
      {Tr("Date:"), DateText(original.date)},
      {Tr("Subject:"), original.subject},
      {Tr("To:"), AddressListText(original.to_addresses)},
      {Tr("Cc:"), AddressListText(original.cc_addresses)},
  };
  for (const auto& [name, value] : headers) {
    if (!value.isEmpty()) {
      html += QStringLiteral("<b>") + name.toHtmlEscaped() +
              QStringLiteral("</b> ") + value.toHtmlEscaped() +
              QStringLiteral("<br>");
    }
  }
  return html + QStringLiteral("</div><br>") + EmbeddableBody(original);
}

}  // namespace

QVariantMap BuildResponse(const MailsyncBody& original, ResponseKind kind,
                          const QString& own_email) {
  const bool forward = kind == ResponseKind::kForward;
  const QString own = own_email.toLower();
  QVariantMap response;

  QSet<QString> taken;
  Recipients to(&taken);
  Recipients cc(&taken);
  if (!forward) {
    const std::vector<MailsyncAddress>& from = original.from_addresses;
    const bool from_self =
        !from.empty() && from.front().email.toLower() == own;
    taken.insert(own);
    if (from_self) {
      to.Add(original.to_addresses);
    } else {
      to.Add(original.reply_to_addresses.empty() ? from
                                                 : original.reply_to_addresses);
      // A Reply-To of nobody but this account.
      if (to.list().isEmpty()) {
        to.Add(from);
      }
    }
    if (kind == ResponseKind::kReplyAll) {
      cc.Add(original.to_addresses);
      cc.Add(original.cc_addresses);
    }
    // A note to oneself.
    if (to.list().isEmpty() && cc.list().isEmpty()) {
      taken.remove(own);
      to.Add(from);
    }
  }
  response.insert(QStringLiteral("to"), to.list());
  response.insert(QStringLiteral("cc"), cc.list());
  response.insert(QStringLiteral("bcc"), QVariantList());
  response.insert(QStringLiteral("subject"),
                  forward ? ForwardSubject(original.subject)
                          : ReplySubject(original.subject));

  QVariantList images;
  QStringList attachments;
  int missing = 0;
  if (!original.body.isEmpty()) {
    response.insert(QStringLiteral("quoteHtml"),
                    forward ? ForwardQuote(original) : ReplyQuote(original));
    for (const MailsyncInlineImage& image : original.inline_images) {
      images.append(QVariantMap{
          {QStringLiteral("contentId"), image.content_id},
          {QStringLiteral("path"), image.path},
          {QStringLiteral("mimeType"), QString::fromLatin1(image.mime_type)}});
    }
  }
  if (forward) {
    for (const MailsyncAttachment& attachment : original.attachments) {
      if (attachment.path.isEmpty()) {
        ++missing;
      } else {
        attachments.append(attachment.path);
      }
    }
  }
  response.insert(QStringLiteral("inlineImages"), images);
  response.insert(QStringLiteral("attachments"), attachments);
  response.insert(QStringLiteral("missingAttachments"), missing);
  response.insert(forward ? QStringLiteral("forwardedMessageId")
                          : QStringLiteral("replyToMessageId"),
                  original.header_message_id);
  return response;
}

QString AppendQuote(const QString& html, const QString& quote_html) {
  if (quote_html.isEmpty()) {
    return html;
  }
  static const QRegularExpression body_start(
      QStringLiteral(R"(<body\b[^>]*>)"));
  const QRegularExpressionMatch start = body_start.match(html);
  const qsizetype end = html.lastIndexOf(QStringLiteral("</body>"));
  if (!start.hasMatch() || end < start.capturedEnd()) {
    return html + QStringLiteral("<br>") + quote_html;
  }
  // Qt's rules for the paragraphs and lines it writes are not for those of the
  // original, which may break its source anywhere, and draw lines by borders.
  QString head = html.left(start.capturedEnd());
  head.replace(QStringLiteral("p, li { white-space: pre-wrap; }"),
               QStringLiteral(".gxde-mail-text p, .gxde-mail-text li "
                              "{ white-space: pre-wrap; }"));
  head.replace(QStringLiteral("\nhr {"),
               QStringLiteral("\n.gxde-mail-text hr {"));
  return head + QStringLiteral("<div class=\"gxde-mail-text\">") +
         html.mid(start.capturedEnd(), end - start.capturedEnd()) +
         QStringLiteral("</div><br>") + quote_html + html.mid(end);
}

QString QuotePage(const QString& quote_html) {
  return QStringLiteral(
             "<!DOCTYPE html><html><head><meta charset=\"utf-8\"></head>"
             "<body style=\"margin: 12px; background: #ffffff; "
             "color: #1a1a1a; font-family: sans-serif; font-size: 14px;\">") +
         quote_html + QStringLiteral("</body></html>");
}

}  // namespace utils
}  // namespace mail
}  // namespace gxde
