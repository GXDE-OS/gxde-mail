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
 * Email signature management module.
 */

#ifndef SRC_MAIL_SIGNATURE_SIGNATURE_MANAGER_H_
#define SRC_MAIL_SIGNATURE_SIGNATURE_MANAGER_H_

#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

#include "src/utils/signature_store/signature_store.h"

namespace gxde {
namespace mail {
namespace controllers {

/**
 * @brief Keeps the signatures, and which one each account uses by default.
 *
 * Changes are saved shortly after they are made, and when it goes.
 */
class SignatureManager : public QObject {
  Q_OBJECT

  Q_PROPERTY(QVariantList signatures READ signatures NOTIFY signaturesChanged)
  Q_PROPERTY(QString error READ error NOTIFY errorChanged)

 public:
  explicit SignatureManager(QObject* parent = nullptr);
  ~SignatureManager() override;

  QVariantList signatures() const;
  QString error() const;

  Q_INVOKABLE QString addSignature();
  Q_INVOKABLE void updateSignature(const QString& id, const QString& name,
                                   const QString& html);
  Q_INVOKABLE void removeSignature(const QString& id);
  Q_INVOKABLE QString signatureHtml(const QString& id) const;

  /**
   * @brief The ID of the signature the account puts under new messages, or
   *        under replies and forwards (@p reply); empty for none.
   */
  Q_INVOKABLE QString defaultSignature(const QString& account_id,
                                       bool reply) const;
  // An empty @p id is no signature.
  Q_INVOKABLE void setDefaultSignature(const QString& account_id, bool reply,
                                       const QString& id);

  /**
   * @brief Copies the image at @p url for a signature to show.
   * @return The URL of the copy, or empty, with error set.
   */
  Q_INVOKABLE QUrl importImage(const QUrl& url);

 signals:
  void signaturesChanged();
  // Defaults changed.
  void defaultsChanged();
  void errorChanged();

 private:
  void SetError(const QString& error);
  void ScheduleSave();
  void Save();
  bool Exists(const QString& id) const;

  utils::SignatureStore store_;
  QString error_;
  QTimer save_timer_;
};

}  // namespace controllers
}  // namespace mail
}  // namespace gxde

#endif  // SRC_MAIL_SIGNATURE_SIGNATURE_MANAGER_H_
