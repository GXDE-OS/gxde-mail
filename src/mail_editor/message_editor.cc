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
 * Rich text formatting for the message body of the compose window.
 */

#include <QBuffer>
#include <QClipboard>
#include <QFile>
#include <QGuiApplication>
#include <QImageReader>
#include <QMimeData>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextList>

#include <algorithm>
#include <functional>
#include <vector>

#include "src/mail_editor/message_editor.h"

namespace gxde {
namespace mail {
namespace controllers {

namespace {

// Marks the blocks of the signature.
constexpr int kSignatureProperty = QTextFormat::UserProperty + 1;
// Images wider than this are shown, and sent, at this width.
constexpr int kMaxImageWidth = 480;

QTextImageFormat MakeImageFormat(const QString& source, const QSize& size) {
  QTextImageFormat image;
  image.setName(source);
  if (size.isValid() && size.width() > kMaxImageWidth) {
    image.setWidth(kMaxImageWidth);
    image.setHeight(size.height() * qreal(kMaxImageWidth) / size.width());
  }
  return image;
}

QString ImageDataUrl(const QByteArray& bytes, const QString& mime_type) {
  return QStringLiteral("data:") + mime_type + QStringLiteral(";base64,") +
         QString::fromLatin1(bytes.toBase64());
}

bool IsSignature(const QTextBlock& block) {
  return block.blockFormat().boolProperty(kSignatureProperty);
}

QTextListFormat::Style ListFormatStyle(int style) {
  return style == 2 ? QTextListFormat::ListDecimal : QTextListFormat::ListDisc;
}

// The blocks the range from @p start to @p end touches.
std::vector<QTextBlock> BlocksBetween(QTextDocument* document, int start,
                                      int end) {
  std::vector<QTextBlock> blocks;
  const QTextBlock last = document->findBlock(std::max(start, end));
  for (QTextBlock block = document->findBlock(std::min(start, end));
       block.isValid(); block = block.next()) {
    blocks.push_back(block);
    if (block == last) {
      break;
    }
  }
  return blocks;
}

// Calls @p change with a cursor over each run of equally formatted text from
// @p start to @p end, and that run's format.
void ForEachFormatRun(
    QTextDocument* document, int start, int end,
    const std::function<void(QTextCursor&, QTextCharFormat)>& change) {
  for (const QTextBlock& block : BlocksBetween(document, start, end)) {
    for (auto it = block.begin(); !it.atEnd(); ++it) {
      const QTextFragment fragment = it.fragment();
      const int from = std::max(fragment.position(), start);
      const int to =
          std::min(fragment.position() + fragment.length(), end);
      if (from >= to) {
        continue;
      }
      QTextCursor cursor(document);
      cursor.setPosition(from);
      cursor.setPosition(to, QTextCursor::KeepAnchor);
      change(cursor, fragment.charFormat());
    }
  }
}

void ClearForeground(QTextDocument* document, int start, int end) {
  ForEachFormatRun(document, start, end,
                   [](QTextCursor& cursor, QTextCharFormat format) {
                     format.clearForeground();
                     cursor.setCharFormat(format);
                   });
}

// Takes the blocks out of their lists and their indents.
void MakePlainParagraphs(const std::vector<QTextBlock>& blocks) {
  for (const QTextBlock& block : blocks) {
    if (QTextList* list = block.textList()) {
      list->remove(block);
    }
    QTextBlockFormat format = block.blockFormat();
    format.setIndent(0);
    format.setObjectIndex(-1);
    QTextCursor(block).setBlockFormat(format);
  }
}

}  // namespace

MessageEditor::MessageEditor(QObject* parent) : QObject(parent) {}

QQuickTextDocument* MessageEditor::textDocument() const {
  return text_document_;
}

void MessageEditor::setTextDocument(QQuickTextDocument* document) {
  if (text_document_ == document) {
    return;
  }
  if (QTextDocument* old = this->document()) {
    disconnect(old, nullptr, this, nullptr);
  }
  text_document_ = document;
  if (QTextDocument* current = this->document()) {
    connect(current, &QTextDocument::contentsChange, this,
            &MessageEditor::OnContentsChange);
    // Undo and redo change formats too.
    connect(current, &QTextDocument::contentsChanged, this,
            &MessageEditor::formatChanged);
    connect(current, &QTextDocument::contentsChanged, this,
            &MessageEditor::hasTextChanged);
  }
  emit textDocumentChanged();
  emit formatChanged();
  emit hasTextChanged();
}

int MessageEditor::cursorPosition() const { return cursor_position_; }

void MessageEditor::setCursorPosition(int position) {
  if (cursor_position_ == position) {
    return;
  }
  cursor_position_ = position;
  // Moved somewhere else than where typing took it.
  if (position != typed_up_to_) {
    ClearPending();
  }
  emit cursorPositionChanged();
  emit formatChanged();
}

int MessageEditor::selectionStart() const { return selection_start_; }

void MessageEditor::setSelectionStart(int position) {
  if (selection_start_ == position) {
    return;
  }
  selection_start_ = position;
  emit selectionChanged();
  emit formatChanged();
}

int MessageEditor::selectionEnd() const { return selection_end_; }

void MessageEditor::setSelectionEnd(int position) {
  if (selection_end_ == position) {
    return;
  }
  selection_end_ = position;
  emit selectionChanged();
  emit formatChanged();
}

bool MessageEditor::bold() const {
  return CurrentCharFormat().fontWeight() >= QFont::DemiBold;
}

bool MessageEditor::italic() const { return CurrentCharFormat().fontItalic(); }

bool MessageEditor::underline() const {
  const QTextCharFormat format = CurrentCharFormat();
  return format.fontUnderline() && !format.isAnchor();
}

bool MessageEditor::strikeout() const {
  return CurrentCharFormat().fontStrikeOut();
}

QColor MessageEditor::textColor() const {
  const QTextCharFormat format = CurrentCharFormat();
  if (!format.hasProperty(QTextFormat::ForegroundBrush) || format.isAnchor()) {
    return {};
  }
  return format.foreground().color();
}

int MessageEditor::listStyle() const {
  QTextDocument* doc = document();
  if (doc == nullptr) {
    return 0;
  }
  const QTextList* list = Cursor().currentList();
  if (list == nullptr) {
    return 0;
  }
  return list->format().style() == QTextListFormat::ListDecimal ? 2 : 1;
}

QString MessageEditor::link() const {
  const QTextCharFormat format = CurrentCharFormat();
  return format.isAnchor() ? format.anchorHref() : QString();
}

QString MessageEditor::selectedText() const {
  if (document() == nullptr || !HasSelection()) {
    return {};
  }
  QString text = Cursor().selectedText();
  text.replace(QChar::ParagraphSeparator, QLatin1Char('\n'));
  return text;
}

void MessageEditor::setBold(bool bold) {
  QTextCharFormat format;
  format.setFontWeight(bold ? QFont::Bold : QFont::Normal);
  MergeCharFormat(format);
}

void MessageEditor::setItalic(bool italic) {
  QTextCharFormat format;
  format.setFontItalic(italic);
  MergeCharFormat(format);
}

void MessageEditor::setUnderline(bool underline) {
  QTextCharFormat format;
  format.setFontUnderline(underline);
  MergeCharFormat(format);
}

void MessageEditor::setStrikeout(bool strikeout) {
  QTextCharFormat format;
  format.setFontStrikeOut(strikeout);
  MergeCharFormat(format);
}

void MessageEditor::setTextColor(const QColor& color) {
  if (!color.isValid()) {
    resetTextColor();
    return;
  }
  QTextCharFormat format;
  format.setForeground(color);
  pending_clear_color_ = false;
  MergeCharFormat(format);
}

void MessageEditor::resetTextColor() {
  QTextDocument* doc = document();
  if (doc == nullptr) {
    return;
  }
  // A property cannot be merged away; it is cleared run by run.
  if (HasSelection()) {
    applying_ = true;
    ClearForeground(doc, std::min(selection_start_, selection_end_),
                    std::max(selection_start_, selection_end_));
    applying_ = false;
  } else {
    pending_.clearForeground();
    pending_clear_color_ = true;
    typed_up_to_ = cursor_position_;
  }
  emit formatChanged();
}

void MessageEditor::toggleList(int style) {
  QTextDocument* doc = document();
  if (doc == nullptr) {
    return;
  }
  const QTextListFormat::Style wanted = ListFormatStyle(style);
  const std::vector<QTextBlock> blocks =
      BlocksBetween(doc, selection_start_, selection_end_);
  QTextCursor cursor = Cursor();
  QTextList* list = cursor.currentList();

  applying_ = true;
  cursor.beginEditBlock();
  if (list != nullptr && list->format().style() == wanted) {
    MakePlainParagraphs(blocks);
  } else if (list != nullptr) {
    QTextListFormat format = list->format();
    format.setStyle(wanted);
    list->setFormat(format);
  } else {
    QTextListFormat format;
    format.setStyle(wanted);
    format.setIndent(1);
    QTextList* created = nullptr;
    for (const QTextBlock& block : blocks) {
      if (created == nullptr) {
        created = QTextCursor(block).createList(format);
      } else {
        created->add(block);
      }
    }
  }
  cursor.endEditBlock();
  applying_ = false;
  emit formatChanged();
}

void MessageEditor::indent(int levels) {
  QTextDocument* doc = document();
  if (doc == nullptr || levels == 0) {
    return;
  }
  const std::vector<QTextBlock> blocks =
      BlocksBetween(doc, selection_start_, selection_end_);

  applying_ = true;
  QTextCursor edit(doc);
  edit.beginEditBlock();
  // Consecutive items of one list move together into one list a level
  // deeper or shallower, so their numbering goes on.
  QTextList* from_list = nullptr;
  QTextList* to_list = nullptr;
  for (const QTextBlock& block : blocks) {
    if (QTextList* list = block.textList()) {
      QTextListFormat format = list->format();
      const int indent = std::max(1, format.indent() + levels);
      if (indent == format.indent()) {
        continue;
      }
      if (list != from_list || to_list == nullptr) {
        from_list = list;
        format.setIndent(indent);
        to_list = QTextCursor(block).createList(format);
      } else {
        to_list->add(block);
      }
      continue;
    }
    from_list = nullptr;
    to_list = nullptr;
    QTextBlockFormat format = block.blockFormat();
    format.setIndent(std::max(0, format.indent() + levels));
    QTextCursor(block).setBlockFormat(format);
  }
  edit.endEditBlock();
  applying_ = false;
  emit formatChanged();
}

void MessageEditor::insertLink(const QString& url, const QString& text) {
  QTextDocument* doc = document();
  const QString href = url.trimmed();
  if (doc == nullptr || href.isEmpty()) {
    return;
  }
  QTextCharFormat format;
  format.setAnchor(true);
  format.setAnchorHref(href);
  format.setFontUnderline(true);
  format.setForeground(QColor(0x1a, 0x73, 0xd1));

  if (HasSelection()) {
    applying_ = true;
    Cursor().mergeCharFormat(format);
    applying_ = false;
    emit formatChanged();
    return;
  }

  const QString label = text.trimmed().isEmpty() ? href : text.trimmed();
  QTextCursor cursor = Cursor();
  applying_ = true;
  cursor.insertText(label, format);
  applying_ = false;

  // Text typed after the link is not part of it.
  ClearPending();
  pending_.setAnchor(false);
  pending_.setAnchorHref(QString());
  pending_.setFontUnderline(false);
  pending_clear_color_ = true;
  typed_up_to_ = cursor.position();
  emit formatChanged();
}

void MessageEditor::clearFormatting() {
  QTextDocument* doc = document();
  if (doc == nullptr) {
    return;
  }
  applying_ = true;
  QTextCursor cursor = Cursor();
  cursor.beginEditBlock();
  if (HasSelection()) {
    cursor.setCharFormat(QTextCharFormat());
  }
  MakePlainParagraphs(BlocksBetween(doc, selection_start_, selection_end_));
  cursor.endEditBlock();
  applying_ = false;

  if (!HasSelection()) {
    ClearPending();
    pending_reset_ = true;
    typed_up_to_ = cursor_position_;
  }
  emit formatChanged();
}

bool MessageEditor::hasText() const {
  QTextDocument* doc = document();
  if (doc == nullptr) {
    return false;
  }
  for (QTextBlock block = doc->begin(); block.isValid(); block = block.next()) {
    // An image is an object replacement character, which is not a space.
    if (!IsSignature(block) && !block.text().trimmed().isEmpty()) {
      return true;
    }
  }
  return false;
}

void MessageEditor::insertImage(const QUrl& url) {
  if (document() == nullptr || !url.isValid()) {
    return;
  }
  if (!url.isLocalFile()) {
    Cursor().insertImage(MakeImageFormat(url.toString(), {}));
    return;
  }
  const QString path = url.toLocalFile();
  const QSize size = QImageReader(path).size();
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    return;
  }
  const QByteArray raw = file.readAll();
  const QString mime = QMimeDatabase().mimeTypeForData(raw).name();
  if (mime == QStringLiteral("image/png") ||
      mime == QStringLiteral("image/jpeg") ||
      mime == QStringLiteral("image/gif") ||
      mime == QStringLiteral("image/webp")) {
    Cursor().insertImage(MakeImageFormat(ImageDataUrl(raw, mime), size));
    return;
  }
  const QImage bitmap(path);
  QBuffer png;
  if (bitmap.isNull() || !png.open(QIODevice::WriteOnly) ||
      !bitmap.save(&png, "PNG")) {
    return;
  }
  Cursor().insertImage(MakeImageFormat(
      ImageDataUrl(png.data(), QStringLiteral("image/png")), bitmap.size()));
}

bool MessageEditor::pasteImage() {
  const QClipboard* clipboard = QGuiApplication::clipboard();
  const QMimeData* mime = clipboard->mimeData();
  if (document() == nullptr || mime == nullptr || !mime->hasImage()) {
    return false;
  }
  if (mime->hasHtml() &&
      !mime->html().contains(QStringLiteral("file://"), Qt::CaseInsensitive)) {
    return false;
  }
  const QImage bitmap = clipboard->image();
  QBuffer png;
  if (bitmap.isNull() || !png.open(QIODevice::WriteOnly) ||
      !bitmap.save(&png, "PNG")) {
    return false;
  }
  Cursor().insertImage(MakeImageFormat(
      ImageDataUrl(png.data(), QStringLiteral("image/png")), bitmap.size()));
  return true;
}

void MessageEditor::setSignature(const QString& html) {
  QTextDocument* doc = document();
  if (doc == nullptr) {
    return;
  }
  applying_ = true;
  QTextCursor cursor(doc);
  cursor.beginEditBlock();

  // The signature there, with the line break and the empty line before it.
  QTextBlock first = doc->begin();
  while (first.isValid() && !IsSignature(first)) {
    first = first.next();
  }
  if (first.isValid()) {
    int start = first.position();
    QTextBlock before = first.previous();
    if (before.isValid()) {
      start = before.position() + before.length() - 1;
      if (before.text().isEmpty() && before.previous().isValid()) {
        start = before.previous().position() + before.previous().length() - 1;
      }
    }
    // The block the removal ends in gives its format to the one it starts in,
    // which would make that one part of the signature.
    const QTextBlock kept = doc->findBlock(start);
    const QTextBlockFormat kept_format =
        IsSignature(kept) ? QTextBlockFormat() : kept.blockFormat();
    cursor.setPosition(start);
    cursor.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    cursor.setBlockFormat(kept_format);
  }

  if (!html.trimmed().isEmpty()) {
    // An empty line, then the signature, in a format of its own.
    cursor.movePosition(QTextCursor::End);
    cursor.insertBlock(QTextBlockFormat(), QTextCharFormat());
    cursor.insertBlock(QTextBlockFormat(), QTextCharFormat());
    const int signature_start = cursor.position();
    cursor.insertHtml(html);
    QTextBlockFormat mark;
    mark.setProperty(kSignatureProperty, true);
    for (QTextBlock block = doc->findBlock(signature_start); block.isValid();
         block = block.next()) {
      QTextCursor(block).mergeBlockFormat(mark);
    }
  }
  cursor.endEditBlock();
  applying_ = false;
  emit hasTextChanged();
}

void MessageEditor::insertPlainText(const QString& text) {
  QTextDocument* doc = document();
  if (doc == nullptr || text.isEmpty()) {
    return;
  }
  QTextCursor cursor(doc);
  cursor.movePosition(QTextCursor::Start);
  // Line breaks become paragraphs, as typed ones do.
  cursor.insertText(text, QTextCharFormat());
  emit hasTextChanged();
}

QString MessageEditor::html() const {
  QTextDocument* doc = document();
  if (doc == nullptr) {
    return {};
  }
  QString html = doc->toHtml();
  // For mail clients: no Qt rich text marker, and a generic font rather than
  // the one of this desktop.
  static const QRegularExpression qt_marker(
      QStringLiteral(R"(<meta name="qrichtext"[^>]*>)"));
  static const QRegularExpression body_style(
      QStringLiteral(R"(<body style="[^"]*">)"));
  html.remove(qt_marker);
  html.replace(body_style,
               QStringLiteral(R"(<body style="font-family: sans-serif; )"
                              R"(font-size: 14px;">)"));
  return html;
}

QString MessageEditor::plainText() const {
  QTextDocument* doc = document();
  return doc != nullptr ? doc->toPlainText() : QString();
}

QTextDocument* MessageEditor::document() const {
  return text_document_ != nullptr ? text_document_->textDocument() : nullptr;
}

bool MessageEditor::HasSelection() const {
  return selection_start_ != selection_end_;
}

QTextCursor MessageEditor::Cursor() const {
  QTextDocument* doc = document();
  QTextCursor cursor(doc);
  const int last = std::max(0, doc->characterCount() - 1);
  if (HasSelection()) {
    cursor.setPosition(std::clamp(selection_start_, 0, last));
    cursor.setPosition(std::clamp(selection_end_, 0, last),
                       QTextCursor::KeepAnchor);
  } else {
    cursor.setPosition(std::clamp(cursor_position_, 0, last));
  }
  return cursor;
}

QTextCharFormat MessageEditor::CurrentCharFormat() const {
  QTextDocument* doc = document();
  if (doc == nullptr) {
    return {};
  }
  QTextCursor cursor(doc);
  const int last = std::max(0, doc->characterCount() - 1);
  if (HasSelection()) {
    // The first selected character.
    cursor.setPosition(std::clamp(
        std::min(selection_start_, selection_end_) + 1, 0, last));
    return cursor.charFormat();
  }
  cursor.setPosition(std::clamp(cursor_position_, 0, last));
  QTextCharFormat format =
      pending_reset_ ? QTextCharFormat() : cursor.charFormat();
  if (pending_clear_color_) {
    format.clearForeground();
  }
  format.merge(pending_);
  return format;
}

void MessageEditor::MergeCharFormat(const QTextCharFormat& format) {
  if (document() == nullptr) {
    return;
  }
  if (HasSelection()) {
    applying_ = true;
    Cursor().mergeCharFormat(format);
    applying_ = false;
  } else {
    pending_.merge(format);
    typed_up_to_ = cursor_position_;
  }
  emit formatChanged();
}

void MessageEditor::OnContentsChange(int position, int removed, int added) {
  if (applying_ || added <= removed) {
    return;
  }
  EndLinkAt(position, added);
  if (position != typed_up_to_) {
    return;
  }
  const bool pending = pending_reset_ || pending_clear_color_ ||
                       !pending_.properties().isEmpty();
  typed_up_to_ = position + added;
  if (!pending) {
    return;
  }

  // Text typed where formats were chosen with no selection gets them.
  QTextDocument* doc = document();
  QTextCursor cursor(doc);
  cursor.setPosition(position);
  cursor.setPosition(position + added, QTextCursor::KeepAnchor);
  applying_ = true;
  if (pending_reset_) {
    cursor.setCharFormat(QTextCharFormat());
  }
  if (pending_clear_color_) {
    ClearForeground(doc, position, position + added);
  }
  cursor.mergeCharFormat(pending_);
  applying_ = false;
}

void MessageEditor::EndLinkAt(int position, int added) {
  // Only typing, not pasting.
  if (added > 4) {
    return;
  }
  QTextDocument* doc = document();
  QTextCursor cursor(doc);
  cursor.setPosition(position + added);
  const QTextCharFormat typed = cursor.charFormat();
  if (!typed.isAnchor()) {
    return;
  }
  // Typed inside the link, which goes on after it.
  if (!cursor.atBlockEnd()) {
    cursor.movePosition(QTextCursor::NextCharacter);
    const QTextCharFormat next = cursor.charFormat();
    if (next.isAnchor() && next.anchorHref() == typed.anchorHref()) {
      return;
    }
  }
  applying_ = true;
  ForEachFormatRun(doc, position, position + added,
                   [](QTextCursor& run, QTextCharFormat format) {
                     format.setAnchor(false);
                     format.clearProperty(QTextFormat::AnchorHref);
                     format.clearProperty(QTextFormat::TextUnderlineStyle);
                     format.clearProperty(QTextFormat::FontUnderline);
                     format.clearForeground();
                     run.setCharFormat(format);
                   });
  applying_ = false;
}

void MessageEditor::ClearPending() {
  const bool had = pending_reset_ || pending_clear_color_ ||
                   !pending_.properties().isEmpty();
  pending_ = QTextCharFormat();
  pending_reset_ = false;
  pending_clear_color_ = false;
  typed_up_to_ = -1;
  if (had) {
    emit formatChanged();
  }
}

}  // namespace controllers
}  // namespace mail
}  // namespace gxde
