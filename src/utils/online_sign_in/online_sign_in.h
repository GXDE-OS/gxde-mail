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
 * Signs in to Google and Microsoft accounts for GNOME Online Accounts.
 */

#ifndef SRC_UTILS_ONLINE_SIGN_IN_ONLINE_SIGN_IN_H_
#define SRC_UTILS_ONLINE_SIGN_IN_ONLINE_SIGN_IN_H_

#include <QDBusContext>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

namespace gxde {
namespace mail {
namespace utils {

/**
 * @brief How a GNOME Online Accounts OAuth2 provider signs in: GOA's own
 *        values, so that GOA keeps the account's tokens fresh as it does for
 *        an account it added itself.
 */
struct OnlineProvider {
  // GOA's provider type: "google" or "ms_graph".
  QString goa_type;
  QString client_id;
  // Empty for a client without one.
  QString client_secret;
  QString authorization_uri;
  QString token_uri;
  QString redirect_uri;
  QString scope;
  // Where the account's address is read, with the new access token.
  QUrl identity_uri;
  // Kept by GOA with the account (its key file).
  QMap<QString, QString> details;
};

/**
 * @brief Adds a Google or Microsoft account to GNOME Online Accounts, signing
 *        in as GOA's own dialog does, in the default browser.
 *
 * The sign-in uses GOA's OAuth2 clients, so the provider's page says it is
 * GNOME that is signed in to. The browser's redirect reaches GOA's
 * goa-oauth2-handler, which forwards it on the session bus to whoever owns
 * org.gnome.OnlineAccounts.OAuth2: this object, while it signs in. The tokens
 * then go to GOA's Manager.AddAccount, and GOA refreshes them from there on.
 */
class OnlineSignIn : public QObject, protected QDBusContext {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.gnome.OnlineAccounts.OAuth2")
  // GOA is there, with its redirect handler.
  Q_PROPERTY(bool available READ available CONSTANT)
  // GOA's handler takes the redirect of GOA's Google client.
  Q_PROPERTY(bool googleAvailable READ googleAvailable CONSTANT)
  // "" when idle, "browser" while the browser signs in, "adding" after.
  Q_PROPERTY(QString state READ state NOTIFY stateChanged)

 public:
  explicit OnlineSignIn(QObject* parent = nullptr);
  ~OnlineSignIn() override;

  bool available() const;
  bool googleAvailable() const;
  QString state() const;

  /**
   * @brief Opens the provider's sign-in page in the browser.
   * @param kind      "google", "outlook" or "outlookWork".
   * @param tenant    For "outlookWork": the organization's tenant, or empty
   *                  for any organization.
   * @param client_id For "outlookWork": the organization's client, or empty
   *                  for GOA's.
   */
  Q_INVOKABLE void start(const QString& kind, const QString& tenant,
                         const QString& client_id);
  // Stops waiting for the browser.
  Q_INVOKABLE void cancel();
  // Copies the sign-in page's address, for another browser.
  Q_INVOKABLE void copyLink() const;

  static OnlineProvider Google();
  static OnlineProvider Microsoft(const QString& tenant,
                                  const QString& client_id);

  // Signs in with the provider given; start() picks one of the above.
  void Start(const OnlineProvider& provider);
  // How the sign-in page is opened: the default browser unless set.
  void SetUrlOpener(std::function<bool(const QUrl&)> opener);

 public slots:
  // org.gnome.OnlineAccounts.OAuth2.Response, called by goa-oauth2-handler
  // with the URI the browser was redirected to.
  Q_SCRIPTABLE void Response(const QString& client_id,
                             const QString& response);

 signals:
  void stateChanged();
  // The GOA account, by the last part of its D-Bus path.
  void added(const QString& accountId);
  void failed(const QString& message);

 private:
  void SetState(const QString& state);
  void Fail(const QString& message);
  void ReleaseBusName();
  void RequestTokens(const QString& code);
  void RequestIdentity();
  void CheckDuplicate();
  void AddAccount();
  // The error a provider's reply gives, for the user.
  QString ReplyError(QNetworkReply* reply, const QByteArray& body) const;

  QNetworkAccessManager* network_;
  QPointer<QNetworkReply> reply_;
  std::function<bool(const QUrl&)> open_url_;
  bool registered_ = false;
  // Bumped by every start and cancel; replies of an earlier one are dropped.
  int attempt_ = 0;

  QString state_;
  OnlineProvider provider_;
  QUrl request_uri_;
  QString code_verifier_;
  QString state_token_;
  QString access_token_;
  QString refresh_token_;
  qint64 expires_in_ = 0;
  QString identity_;
  QString presentation_identity_;
};

}  // namespace utils
}  // namespace mail
}  // namespace gxde

#endif  // SRC_UTILS_ONLINE_SIGN_IN_ONLINE_SIGN_IN_H_
