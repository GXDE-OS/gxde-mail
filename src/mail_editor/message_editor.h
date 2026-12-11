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

#ifndef SRC_CONTROLLERS_MESSAGE_EDITOR_H_
#define SRC_CONTROLLERS_MESSAGE_EDITOR_H_

#include <QColor>
#include <QObject>
#include <QPointer>
#include <QQuickTextDocument>
#include <QString>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QUrl>

namespace gxde {
namespace mail {
namespace controllers {

/**
 * @brief Formats the text of a QML TextArea.
 *
 * Bind textDocument, cursorPosition, selectionStart and selectionEnd to the
 * TextArea.  Formatting a selection changes it at once; formatting with no
 * selection applies to the text typed next at the cursor, as in a word
 * processor.
 */
class MessageEditor : public QObject {
  Q_OBJECT

  Q_PROPERTY(QQuickTextDocument* textDocument READ textDocument WRITE
                 setTextDocument NOTIFY textDocumentChanged)
  Q_PROPERTY(int cursorPosition READ cursorPosition WRITE setCursorPosition
                 NOTIFY cursorPositionChanged)
  Q_PROPERTY(int selectionStart READ selectionStart WRITE setSelectionStart
                 NOTIFY selectionChanged)
  Q_PROPERTY(int selectionEnd READ selectionEnd WRITE setSelectionEnd NOTIFY
                 selectionChanged)

  // The format at the cursor, or at the start of the selection.
  Q_PROPERTY(bool bold READ bold NOTIFY formatChanged)
  Q_PROPERTY(bool italic READ italic NOTIFY formatChanged)
  Q_PROPERTY(bool underline READ underline NOTIFY formatChanged)
  Q_PROPERTY(bool strikeout READ strikeout NOTIFY formatChanged)
  // Invalid when the text has the default color.
  Q_PROPERTY(QColor textColor READ textColor NOTIFY formatChanged)
  // 0: no list, 1: bulleted, 2: numbered.
  Q_PROPERTY(int listStyle READ listStyle NOTIFY formatChanged)
  // The link under the cursor, if any.
  Q_PROPERTY(QString link READ link NOTIFY formatChanged)
  Q_PROPERTY(QString selectedText READ selectedText NOTIFY selectionChanged)
  // Whether anything but the signature has been written.
  Q_PROPERTY(bool hasText READ hasText NOTIFY hasTextChanged)

 public:
  explicit MessageEditor(QObject* parent = nullptr);

  QQuickTextDocument* textDocument() const;
  void setTextDocument(QQuickTextDocument* document);
  int cursorPosition() const;
  void setCursorPosition(int position);
  int selectionStart() const;
  void setSelectionStart(int position);
  int selectionEnd() const;
  void setSelectionEnd(int position);

  bool bold() const;
  bool italic() const;
  bool underline() const;
  bool strikeout() const;
  QColor textColor() const;
  int listStyle() const;
  QString link() const;
  QString selectedText() const;
  bool hasText() const;

  Q_INVOKABLE void setBold(bool bold);
  Q_INVOKABLE void setItalic(bool italic);
  Q_INVOKABLE void setUnderline(bool underline);
  Q_INVOKABLE void setStrikeout(bool strikeout);
  Q_INVOKABLE void setTextColor(const QColor& color);
  // Back to the default color of the text.
  Q_INVOKABLE void resetTextColor();

  /**
   * @brief Turns the selected paragraphs into a list of @p style (1 bulleted,
   *        2 numbered), or back into paragraphs when they are one already.
   */
  Q_INVOKABLE void toggleList(int style);

  /**
   * @brief Indents the selected paragraphs, or list items, one level more
   *        (@p levels > 0) or less (@p levels < 0).
   */
  Q_INVOKABLE void indent(int levels);

  /**
   * @brief Links the selection to @p url, or inserts @p text (the URL when
   *        empty) linked to it at the cursor.
   */
  Q_INVOKABLE void insertLink(const QString& url, const QString& text);

  /**
   * @brief Removes character formats, lists and indents from the selection,
   *        or from the current paragraph and the text typed next.
   */
  Q_INVOKABLE void clearFormatting();

  /**
   * @brief Inserts the image at the file URL @p url at the cursor, scaled
   *        down to fit a message.
   */
  Q_INVOKABLE void insertImage(const QUrl& url);
  Q_INVOKABLE bool pasteImage();

  /**
   * @brief Puts the rich text @p html at the end of the message as its
   *        signature, in place of the one there, or takes it away when empty.
   *
   * What was written around it stays as it is.
   */
  Q_INVOKABLE void setSignature(const QString& html);

  /**
   * @brief Puts the plain text @p text at the start of the message, before
   *        the signature, e.g. the body a mailto: link gives.
   */
  Q_INVOKABLE void insertPlainText(const QString& text);

  Q_INVOKABLE QString html() const;
  Q_INVOKABLE QString plainText() const;

 signals:
  void textDocumentChanged();
  void cursorPositionChanged();
  void selectionChanged();
  void formatChanged();
  void hasTextChanged();

 private:
  QTextDocument* document() const;
  bool HasSelection() const;
  // A cursor over the selection, or at the cursor position.
  QTextCursor Cursor() const;
  // The format shown for the cursor or the selection.
  QTextCharFormat CurrentCharFormat() const;
  void MergeCharFormat(const QTextCharFormat& format);
  void OnContentsChange(int position, int removed, int added);
  // Text typed at the end of a link does not become part of it.
  void EndLinkAt(int position, int added);
  void ClearPending();

  QPointer<QQuickTextDocument> text_document_;
  int cursor_position_ = 0;
  int selection_start_ = 0;
  int selection_end_ = 0;
  // Formats chosen with no selection, for the text typed next.
  QTextCharFormat pending_;
  // That text starts from no format at all (after "clear formatting").
  bool pending_reset_ = false;
  // That text has the default color, which merging pending_ cannot give.
  bool pending_clear_color_ = false;
  // Where the cursor goes after the last insertion; moving it anywhere else
  // drops pending_.
  int typed_up_to_ = -1;
  bool applying_ = false;
};

}  // namespace controllers
}  // namespace mail
}  // namespace gxde

#endif  // SRC_CONTROLLERS_MESSAGE_EDITOR_H_
