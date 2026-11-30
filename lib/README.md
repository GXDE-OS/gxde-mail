## Vendored Third Party Library Information

### Mailspring-Sync
- **Upstream**: https://github.com/Foundry376/Mailspring-Sync.git
- **License**: [GNU General Public License v3.0](./mailspring_sync/LICENSE.md)
- **Upstream commit**: `e735c44bc1e92325aed8d54f77a86f0274460048`
- **Upstream commit date**: Thu Nov 26 11:45:21 2026 -0500
- **Vendored on**: Sat Nov 28 06:41:12 2026 -0600
- **Modification status**: **MODIFIED** by the GXDE Mail project on 2026-11-28
- **Modification license**: The modifications are distributed under the same GNU
  General Public License v3.0 as the upstream project. All original copyright
  notices are retained.

#### Modifications

The following changes were made so GNOME Online Accounts (GOA) OAuth2 accounts
can authenticate without a refresh token. GOA exposes a short-lived access token
but does not expose the refresh token that Mailspring-Sync normally requires.
The host application serves fresh tokens through a localhost endpoint, so
MailSync's existing XOAuth2 token cache refreshes automatically before expiry.

| File | Change |
| --- | --- |
| `MailSync/Models/Account.hpp` | Declared `Account::accessToken()` and `Account::usesExternalTokenEndpoint()`. |
| `MailSync/Models/Account.cpp` | Implemented both methods, accepted `settings.access_token` as an alternative to `refresh_token`/passwords in `Account::valid()`, and added the `external_token_endpoint` flag. |
| `MailSync/MailUtils.cpp` | Uses a pre-fetched `access_token` for IMAP and SMTP XOAUTH2 authentication when no refresh token is present. |
| `MailSync/NetworkRequestUtils.cpp` | Honors `MAILSYNC_OAUTH_TOKEN_URL` so the host application can serve refreshed access tokens from GOA. |
| `MailSync/main.cpp` | Skips calendar/contacts workers for accounts that use an external token endpoint, since those workers need separate OAuth scopes. |

No other Mailspring-Sync source files were modified. The other vendored
libraries (including `Vendor/libetpan` and `Vendor/mailcore2`) are unmodified;
the local build steps below do not patch their sources.

### Building MailSync locally

`mailsync` needs `libetpan`, `mailcore2`, and (nominally) `ctemplate`. The
following sequence was used in this workspace:

1. Build libetpan from a path without spaces (`stamp-prepare` breaks on
   spaces):
   ```sh
   cp -a lib/mailspring_sync/Vendor/libetpan /tmp/libetpan
   cd /tmp/libetpan
   ./autogen.sh --disable-db --disable-shared --enable-static --prefix=/tmp/mailsync-deps
   make -j8 && make install
   ```
2. mailcore2's CMake requires ctemplate, but the vendored source no longer uses
   its symbols, so an empty stub is sufficient:
   ```sh
   mkdir -p /tmp/mailsync-deps/include/ctemplate /tmp/mailsync-deps/lib
   : > /tmp/mailsync-deps/include/ctemplate/template.h
   ar rcs /tmp/mailsync-deps/lib/libctemplate.a
   ```
3. Build mailcore2:
   ```sh
   cd lib/mailspring_sync/Vendor/mailcore2
   cmake -S . -B build \
     -DCMAKE_INCLUDE_PATH=/tmp/mailsync-deps/include \
     -DCMAKE_LIBRARY_PATH=/tmp/mailsync-deps/lib \
     -DCMAKE_CXX_FLAGS=-I/tmp/mailsync-deps/include \
     -DCMAKE_C_FLAGS=-I/tmp/mailsync-deps/include
   cmake --build build --target MailCore -j8
   ```
4. Build mailsync:
   ```sh
   cd lib/mailspring_sync
   cmake -S . -B . \
     -DCMAKE_INCLUDE_PATH=/tmp/mailsync-deps/include \
     -DCMAKE_LIBRARY_PATH=/tmp/mailsync-deps/lib \
     -DCMAKE_CXX_FLAGS=-I/tmp/mailsync-deps/include \
     -DCMAKE_C_FLAGS=-I/tmp/mailsync-deps/include
   cmake --build . --target mailsync -j8
   ```

The resulting binary is `lib/mailspring_sync/mailsync`. The app looks for it
there, or at `MAILSYNC_BIN`.

`debian/make-mailsync <build directory>` runs the same steps without writing
into the source tree, leaving the binary at `<build directory>/mailsync/mailsync`.
Configuring GXDE Mail with `-DGXDE_MAIL_MAILSYNC=<that binary>` installs it to
`libexec/gxde-mail/mailspring_sync`, with the time zone files it reads, where
the app looks for it first after `MAILSYNC_BIN`. A release build of MailSync
exits at once (status 2) unless its path holds `mailspring`, hence that
directory name. The Debian package is built this way.

### Abseil
- **Upstream**: https://github.com/abseil/abseil-cpp.git
- **License**: Apache License 2.0, with a few public domain time zone files under `absl/time/internal/cctz`, please refer to [Abseil's own license file](./abseil-cpp/LICENSE).
- **Tag**: `20260817.0` (LTS)
- **Commit ID**: `2065f4ded0558c6f89fee67c8e5228feb4eb960e`
- **Commit date**: Tue Aug 18 08:53:30 2026 -0400
- **Checkout date**: Wed Nov 25 01:19:37 2026 -0600
- **Modification**: The source code and documentations are vendored as-is.
