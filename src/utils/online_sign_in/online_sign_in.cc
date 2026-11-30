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

#include "src/utils/online_sign_in/online_sign_in.h"

#include <QClipboard>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDebug>
#include <QDesktopServices>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QUrlQuery>
#include <QVariantMap>
#include <algorithm>

namespace gxde {
namespace mail {
namespace utils {
namespace {

constexpr QLatin1StringView kGoaService("org.gnome.OnlineAccounts");
constexpr QLatin1StringView kGoaPath("/org/gnome/OnlineAccounts");
constexpr QLatin1StringView kManagerPath("/org/gnome/OnlineAccounts/Manager");
constexpr QLatin1StringView kManagerInterface(
    "org.gnome.OnlineAccounts.Manager");
constexpr QLatin1StringView kAccountInterface(
    "org.gnome.OnlineAccounts.Account");
constexpr QLatin1StringView kObjectManagerInterface(
    "org.freedesktop.DBus.ObjectManager");
// Where goa-oauth2-handler forwards the browser's redirect.
constexpr QLatin1StringView kHandlerName("org.gnome.OnlineAccounts.OAuth2");
constexpr QLatin1StringView kHandlerPath("/org/gnome/OnlineAccounts/OAuth2");
constexpr QLatin1StringView kHandlerDesktopFile(
    "org.gnome.OnlineAccounts.OAuth2.desktop");

// GOA's Google client, as GNOME builds it (meson_options.txt). Its redirect is
// the client's reverse-DNS form, which the handler takes only when GOA was
// built with this client.
constexpr QLatin1StringView kGoogleClientId(
    "44438659992-7kgjeitenc16ssihbtdjbgguch7ju55s.apps.googleusercontent.com");
// Not a secret for an installed application; GOA sends it, as here.
constexpr QLatin1StringView kGoogleClientSecret("-gMLuQyDiI0XrQS_vx_mhuYF");
// GOA's Microsoft 365 client. A Microsoft redirect names its client, so the
// handler takes it whatever client GOA was built with, and the account keeps
// it in its key file for GOA's refreshes.
constexpr QLatin1StringView kMicrosoftClientId(
    "b155a604-3c31-4079-93b0-6bb6aa9d5464");

// The scopes GOA asks for (goagoogleprovider.c, goamsgraphprovider.c), so that
// the account is the same as one added in GNOME's settings.
constexpr QLatin1StringView kGoogleScope(
    "https://www.googleapis.com/auth/userinfo.email "
    "https://www.googleapis.com/auth/userinfo.profile "
    "https://www.googleapis.com/auth/calendar "
    "https://www.google.com/m8/feeds/ "
    "https://www.googleapis.com/auth/carddav "
    "https://mail.google.com/ "
    "https://www.googleapis.com/auth/tasks");
constexpr QLatin1StringView kMicrosoftScope(
    "offline_access calendars.readwrite calendars.readwrite.shared "
    "contacts.readwrite contacts.readwrite.shared files.readwrite "
    "files.readwrite.all mail.readwrite mail.readwrite.shared mail.send "
    "mail.send.shared mailboxsettings.read people.read sites.read.all "
    "sites.readwrite.all tasks.readwrite tasks.readwrite.shared user.read "
    "user.readbasic.all");

constexpr int kTransferTimeoutMs = 30 * 1000;
constexpr int kDBusTimeoutMs = 10 * 1000;

using ManagedObjects = QMap<QDBusObjectPath, QMap<QString, QVariantMap>>;

QString Base64Url(const QByteArray& data) {
  return QString::fromLatin1(data.toBase64(QByteArray::Base64UrlEncoding |
                                           QByteArray::OmitTrailingEquals));
}

QString RandomToken(int bytes) {
  QByteArray data(bytes, Qt::Uninitialized);
  QRandomGenerator::system()->generate(data.begin(), data.end());
  return Base64Url(data);
}

// An application/x-www-form-urlencoded body, or a query: QUrlQuery leaves "+"
// as it is, which a form reads as a space.
QByteArray FormEncode(const QList<std::pair<QString, QString>>& pairs) {
  QByteArray result;
  for (const auto& [key, value] : pairs) {
    if (!result.isEmpty()) {
      result += '&';
    }
    result += QUrl::toPercentEncoding(key) + '=' +
              QUrl::toPercentEncoding(value);
  }
  return result;
}

// The MIME types goa-oauth2-handler takes, from its desktop file.
QStringList HandlerMimeTypes() {
  const QString path = QStandardPaths::locate(
      QStandardPaths::ApplicationsLocation, QString(kHandlerDesktopFile));
  QFile file(path);
  if (path.isEmpty() || !file.open(QIODevice::ReadOnly | QIODevice::Text)) {
    return {};
  }
  while (!file.atEnd()) {
    const QString line = QString::fromUtf8(file.readLine()).trimmed();
    if (line.startsWith(QStringLiteral("MimeType="))) {
      return line.mid(9).split(u';', Qt::SkipEmptyParts);
    }
  }
  return {};
}

// "com.googleusercontent.apps.N" for "N.apps.googleusercontent.com".
QString ReverseDns(const QString& name) {
  QStringList parts = name.split(u'.');
  std::reverse(parts.begin(), parts.end());
  return parts.join(u'.');
}

bool GoaPresent() {
  const QDBusConnectionInterface* bus =
      QDBusConnection::sessionBus().interface();
  if (bus == nullptr) {
    return false;
  }
  return bus->isServiceRegistered(QString(kGoaService)).value() ||
         bus->activatableServiceNames().value().contains(QString(kGoaService));
}

}  // namespace

OnlineSignIn::OnlineSignIn(QObject* parent)
    : QObject(parent),
      network_(new QNetworkAccessManager(this)),
      open_url_([](const QUrl& url) {
        return QDesktopServices::openUrl(url);
      }) {
  qDBusRegisterMetaType<QMap<QString, QString>>();
  qDBusRegisterMetaType<QMap<QString, QVariantMap>>();
  qDBusRegisterMetaType<ManagedObjects>();
}

OnlineSignIn::~OnlineSignIn() { ReleaseBusName(); }

bool OnlineSignIn::available() const {
  static const bool present =
      GoaPresent() && HandlerMimeTypes().contains(
                          QStringLiteral("x-scheme-handler/goa-oauth2"));
  return present;
}

bool OnlineSignIn::googleAvailable() const {
  static const bool present =
      available() &&
      HandlerMimeTypes().contains(QStringLiteral("x-scheme-handler/") +
                                  ReverseDns(QString(kGoogleClientId)));
  return present;
}

QString OnlineSignIn::state() const { return state_; }

OnlineProvider OnlineSignIn::Google() {
  OnlineProvider provider;
  provider.goa_type = QStringLiteral("google");
  provider.client_id = QString(kGoogleClientId);
  provider.client_secret = QString(kGoogleClientSecret);
  provider.authorization_uri =
      QStringLiteral("https://accounts.google.com/o/oauth2/v2/auth");
  provider.token_uri = QStringLiteral("https://oauth2.googleapis.com/token");
  provider.redirect_uri =
      ReverseDns(provider.client_id) + QStringLiteral(":/oauth2redirect");
  provider.scope = QString(kGoogleScope);
  provider.identity_uri = QUrl(QStringLiteral(
      "https://www.googleapis.com/oauth2/v2/userinfo?fields=email"));
  for (const char* key : {"MailEnabled", "CalendarEnabled", "ContactsEnabled"}) {
    provider.details.insert(QString::fromLatin1(key), QStringLiteral("true"));
  }
  return provider;
}

OnlineProvider OnlineSignIn::Microsoft(const QString& tenant,
                                       const QString& client_id) {
  const QString issuer = QString::fromLatin1(QUrl::toPercentEncoding(
      tenant.isEmpty() ? QStringLiteral("common") : tenant));
  OnlineProvider provider;
  provider.goa_type = QStringLiteral("ms_graph");
  provider.client_id =
      client_id.isEmpty() ? QString(kMicrosoftClientId) : client_id;
  provider.authorization_uri =
      QStringLiteral("https://login.microsoftonline.com/%1/oauth2/v2.0/authorize")
          .arg(issuer);
  provider.token_uri =
      QStringLiteral("https://login.microsoftonline.com/%1/oauth2/v2.0/token")
          .arg(issuer);
  provider.redirect_uri =
      QStringLiteral("goa-oauth2://localhost/") + provider.client_id;
  provider.scope = QString(kMicrosoftScope);
  provider.identity_uri = QUrl(QStringLiteral(
      "https://graph.microsoft.com/v1.0/me?$select=mail,userPrincipalName"));
  // As goamsgraphprovider.c's add_account_key_values.
  for (const char* key :
       {"FilesEnabled", "MailEnabled", "CalendarEnabled", "ContactsEnabled"}) {
    provider.details.insert(QString::fromLatin1(key), QStringLiteral("true"));
  }
  provider.details.insert(QStringLiteral("OAuth2AuthorizationUri"),
                          provider.authorization_uri);
  provider.details.insert(QStringLiteral("OAuth2TokenUri"), provider.token_uri);
  provider.details.insert(QStringLiteral("OAuth2ClientId"), provider.client_id);
  provider.details.insert(QStringLiteral("OAuth2RedirectUri"),
                          provider.redirect_uri);
  provider.details.insert(QStringLiteral("OAuth2ClientSecret"), QString());
  return provider;
}

void OnlineSignIn::SetUrlOpener(std::function<bool(const QUrl&)> opener) {
  open_url_ = std::move(opener);
}

void OnlineSignIn::start(const QString& kind, const QString& tenant,
                         const QString& client_id) {
  if (kind == QStringLiteral("google")) {
    Start(Google());
  } else if (kind == QStringLiteral("outlook")) {
    Start(Microsoft(QString(), QString()));
  } else if (kind == QStringLiteral("outlookWork")) {
    // Only work and school accounts, of any organization unless one is given.
    const QString trimmed = tenant.trimmed();
    Start(Microsoft(trimmed.isEmpty() ? QStringLiteral("organizations") : trimmed,
                    client_id.trimmed()));
  }
}

void OnlineSignIn::Start(const OnlineProvider& provider) {
  cancel();
  ++attempt_;
  provider_ = provider;

  // GOA's dialog, or another sign-in, may have the name: only one sign-in can
  // get the redirect.
  QDBusConnection bus = QDBusConnection::sessionBus();
  if (!bus.registerObject(QString(kHandlerPath), this,
                          QDBusConnection::ExportScriptableSlots)) {
    Fail(tr("Could not start signing in."));
    return;
  }
  if (!bus.registerService(QString(kHandlerName))) {
    bus.unregisterObject(QString(kHandlerPath));
    Fail(tr("GNOME Online Accounts is signing in to another account; finish "
            "or cancel that first."));
    return;
  }
  registered_ = true;

  // PKCE (RFC 7636), and a state to tell this sign-in's redirect.
  code_verifier_ = RandomToken(32);
  state_token_ = RandomToken(16);
  const QString challenge = Base64Url(QCryptographicHash::hash(
      code_verifier_.toLatin1(), QCryptographicHash::Sha256));
  request_uri_ = QUrl(
      provider_.authorization_uri + u'?' +
      QString::fromLatin1(FormEncode({
          {QStringLiteral("response_type"), QStringLiteral("code")},
          {QStringLiteral("redirect_uri"), provider_.redirect_uri},
          {QStringLiteral("client_id"), provider_.client_id},
          {QStringLiteral("scope"), provider_.scope},
          {QStringLiteral("code_challenge_method"), QStringLiteral("S256")},
          {QStringLiteral("code_challenge"), challenge},
          {QStringLiteral("state"), state_token_},
          // The account to add may not be the one the browser is in.
          {QStringLiteral("prompt"), QStringLiteral("select_account")},
      })),
      QUrl::StrictMode);

  SetState(QStringLiteral("browser"));
  qInfo().noquote() << "Signing in to a" << provider_.goa_type
                    << "account in the browser";
  if (!open_url_(request_uri_)) {
    // The page offers the link to copy.
    qWarning() << "Could not open the browser";
  }
}

void OnlineSignIn::cancel() {
  ++attempt_;
  ReleaseBusName();
  if (reply_) {
    reply_->abort();
  }
  access_token_.clear();
  refresh_token_.clear();
  code_verifier_.clear();
  SetState(QString());
}

void OnlineSignIn::copyLink() const {
  if (!request_uri_.isEmpty()) {
    QGuiApplication::clipboard()->setText(
        request_uri_.toString(QUrl::FullyEncoded));
  }
}

void OnlineSignIn::Response(const QString& client_id,
                            const QString& response) {
  Q_UNUSED(client_id);
  const QUrl uri(response, QUrl::StrictMode);
  const QUrl redirect(provider_.redirect_uri);
  if (state_ != QStringLiteral("browser") || !uri.isValid() ||
      uri.scheme() != redirect.scheme() || uri.path() != redirect.path()) {
    if (calledFromDBus()) {
      sendErrorReply(QDBusError::InvalidArgs,
                     QStringLiteral("Not the redirect awaited"));
    }
    return;
  }
  const QUrlQuery query(uri);
  if (query.queryItemValue(QStringLiteral("state"), QUrl::FullyDecoded) !=
      state_token_) {
    if (calledFromDBus()) {
      sendErrorReply(QDBusError::InvalidArgs,
                     QStringLiteral("Not the redirect awaited"));
    }
    return;
  }

  // The redirect is this sign-in's: another may have the name now.
  ReleaseBusName();
  const QString error =
      query.queryItemValue(QStringLiteral("error"), QUrl::FullyDecoded);
  const QString code =
      query.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded);
  if (code.isEmpty()) {
    if (error == QStringLiteral("access_denied")) {
      Fail(tr("Signing in was canceled."));
      return;
    }
    const QString description = query.queryItemValue(
        QStringLiteral("error_description"), QUrl::FullyDecoded);
    Fail(tr("Could not sign in: %1")
             .arg(description.isEmpty() ? error : description));
    return;
  }
  SetState(QStringLiteral("adding"));
  RequestTokens(code);
}

void OnlineSignIn::RequestTokens(const QString& code) {
  QList<std::pair<QString, QString>> form = {
      {QStringLiteral("client_id"), provider_.client_id},
      {QStringLiteral("grant_type"), QStringLiteral("authorization_code")},
      {QStringLiteral("redirect_uri"), provider_.redirect_uri},
      {QStringLiteral("code"), code},
      {QStringLiteral("code_verifier"), code_verifier_},
  };
  if (!provider_.client_secret.isEmpty()) {
    form.append({QStringLiteral("client_secret"), provider_.client_secret});
  }
  QNetworkRequest request{QUrl(provider_.token_uri)};
  request.setHeader(QNetworkRequest::ContentTypeHeader,
                    QStringLiteral("application/x-www-form-urlencoded"));
  request.setTransferTimeout(kTransferTimeoutMs);
  reply_ = network_->post(request, FormEncode(form));
  const int attempt = attempt_;
  connect(reply_, &QNetworkReply::finished, this, [this, attempt,
                                                   reply = reply_.data()]() {
    reply->deleteLater();
    if (attempt != attempt_) {
      return;
    }
    const QByteArray body = reply->readAll();
    const QJsonObject json = QJsonDocument::fromJson(body).object();
    access_token_ = json.value(QStringLiteral("access_token")).toString();
    if (reply->error() != QNetworkReply::NoError || access_token_.isEmpty()) {
      Fail(ReplyError(reply, body));
      return;
    }
    refresh_token_ = json.value(QStringLiteral("refresh_token")).toString();
    expires_in_ = json.value(QStringLiteral("expires_in")).toInteger();
    RequestIdentity();
  });
}

void OnlineSignIn::RequestIdentity() {
  QNetworkRequest request(provider_.identity_uri);
  request.setRawHeader("Authorization", "Bearer " + access_token_.toUtf8());
  request.setTransferTimeout(kTransferTimeoutMs);
  reply_ = network_->get(request);
  const int attempt = attempt_;
  connect(reply_, &QNetworkReply::finished, this, [this, attempt,
                                                   reply = reply_.data()]() {
    reply->deleteLater();
    if (attempt != attempt_) {
      return;
    }
    const QByteArray body = reply->readAll();
    if (reply->error() != QNetworkReply::NoError) {
      Fail(ReplyError(reply, body));
      return;
    }
    const QJsonObject json = QJsonDocument::fromJson(body).object();
    if (provider_.goa_type == QStringLiteral("google")) {
      identity_ = json.value(QStringLiteral("email")).toString();
      presentation_identity_ = identity_;
    } else {
      // As GOA: the address is the identity, the sign-in name is shown. A
      // personal account may have no address but its sign-in name.
      presentation_identity_ =
          json.value(QStringLiteral("userPrincipalName")).toString();
      identity_ = json.value(QStringLiteral("mail")).toString();
      if (identity_.isEmpty()) {
        identity_ = presentation_identity_;
      }
      if (presentation_identity_.isEmpty()) {
        presentation_identity_ = identity_;
      }
    }
    if (identity_.isEmpty()) {
      Fail(tr("Could not sign in: the account has no mail address."));
      return;
    }
    CheckDuplicate();
  });
}

void OnlineSignIn::CheckDuplicate() {
  const QDBusMessage call = QDBusMessage::createMethodCall(
      QString(kGoaService), QString(kGoaPath), QString(kObjectManagerInterface),
      QStringLiteral("GetManagedObjects"));
  auto* watcher = new QDBusPendingCallWatcher(
      QDBusConnection::sessionBus().asyncCall(call, kDBusTimeoutMs), this);
  const int attempt = attempt_;
  connect(watcher, &QDBusPendingCallWatcher::finished, this,
          [this, attempt](QDBusPendingCallWatcher* watcher) {
            watcher->deleteLater();
            if (attempt != attempt_) {
              return;
            }
            const QDBusPendingReply<ManagedObjects> reply = *watcher;
            if (reply.isError()) {
              Fail(tr("GNOME Online Accounts did not add the account: %1")
                       .arg(reply.error().message()));
              return;
            }
            for (const auto& interfaces : reply.value()) {
              const QVariantMap account =
                  interfaces.value(QString(kAccountInterface));
              if (account.value(QStringLiteral("ProviderType")).toString() ==
                      provider_.goa_type &&
                  account.value(QStringLiteral("Identity"))
                          .toString()
                          .compare(identity_, Qt::CaseInsensitive) == 0) {
                Fail(tr("%1 is in GNOME Online Accounts already.")
                         .arg(presentation_identity_));
                return;
              }
            }
            AddAccount();
          });
}

void OnlineSignIn::AddAccount() {
  QVariantMap credentials;
  credentials.insert(QStringLiteral("access_token"), access_token_);
  if (expires_in_ > 0) {
    // Microseconds of the wall clock, as GOA keeps it.
    credentials.insert(
        QStringLiteral("access_token_expires_at"),
        QVariant::fromValue<qint64>(
            (QDateTime::currentMSecsSinceEpoch() + expires_in_ * 1000) * 1000));
  }
  if (!refresh_token_.isEmpty()) {
    credentials.insert(QStringLiteral("refresh_token"), refresh_token_);
  }

  QDBusMessage call = QDBusMessage::createMethodCall(
      QString(kGoaService), QString(kManagerPath), QString(kManagerInterface),
      QStringLiteral("AddAccount"));
  call << provider_.goa_type << identity_ << presentation_identity_
       << credentials << QVariant::fromValue(provider_.details);
  auto* watcher = new QDBusPendingCallWatcher(
      QDBusConnection::sessionBus().asyncCall(call, kDBusTimeoutMs), this);
  const int attempt = attempt_;
  connect(watcher, &QDBusPendingCallWatcher::finished, this,
          [this, attempt](QDBusPendingCallWatcher* watcher) {
            watcher->deleteLater();
            if (attempt != attempt_) {
              return;
            }
            const QDBusPendingReply<QDBusObjectPath> reply = *watcher;
            access_token_.clear();
            refresh_token_.clear();
            if (reply.isError()) {
              Fail(tr("GNOME Online Accounts did not add the account: %1")
                       .arg(reply.error().message()));
              return;
            }
            qInfo().noquote() << "Added GNOME Online Account"
                              << reply.value().path();
            SetState(QString());
            emit added(reply.value().path().section(u'/', -1));
          });
}

QString OnlineSignIn::ReplyError(QNetworkReply* reply,
                                 const QByteArray& body) const {
  if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).isNull()) {
    return tr("Could not reach the server; check the network connection.");
  }
  // OAuth2's error (RFC 6749 5.2), Graph's, or Google's.
  const QJsonObject json = QJsonDocument::fromJson(body).object();
  QString message = json.value(QStringLiteral("error_description")).toString();
  const QJsonValue error = json.value(QStringLiteral("error"));
  if (message.isEmpty() && error.isObject()) {
    message = error.toObject().value(QStringLiteral("message")).toString();
  }
  if (message.isEmpty()) {
    message = error.isString() ? error.toString() : reply->errorString();
  }
  return tr("Could not sign in: %1").arg(message);
}

void OnlineSignIn::SetState(const QString& state) {
  if (state_ != state) {
    state_ = state;
    emit stateChanged();
  }
}

void OnlineSignIn::Fail(const QString& message) {
  qWarning().noquote() << "Signing in failed:" << message;
  ++attempt_;
  ReleaseBusName();
  access_token_.clear();
  refresh_token_.clear();
  SetState(QString());
  emit failed(message);
}

void OnlineSignIn::ReleaseBusName() {
  if (!registered_) {
    return;
  }
  registered_ = false;
  QDBusConnection bus = QDBusConnection::sessionBus();
  bus.unregisterService(QString(kHandlerName));
  bus.unregisterObject(QString(kHandlerPath));
}

}  // namespace utils
}  // namespace mail
}  // namespace gxde
