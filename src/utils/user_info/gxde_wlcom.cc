/* Copyright (C) 2026 CharOfString <root@charofstring.cc>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 * -----------------------------------------------------------------------------
 * Vendored from Husky-Panel, IsGxdeWlcom() of
 * src/info_server/current_window/current_window_provider_factory.cc
 * (https://github.com/Flake-Shell/Husky-Panel).
 */

#include <cstring>

#include <QString>
#include <QtGlobal>
#include <wayland-client.h>

#include "src/utils/user_info/gxde_wlcom.h"

namespace gxde {
namespace mail {
namespace utils {
namespace {

constexpr char kGxdeIdentifierInterface[] = "gxde_identifier_v1";

void RegistryGlobal(void* data, wl_registry*, uint32_t, const char* interface,
    uint32_t) {
  if (std::strcmp(interface, kGxdeIdentifierInterface) == 0) {
    *static_cast<bool*>(data) = true;
  }
}

void RegistryGlobalRemove(void*, wl_registry*, uint32_t) {}

constexpr wl_registry_listener kRegistryListener = {
  RegistryGlobal,
  RegistryGlobalRemove,
};

bool ProbeGxdeIdentifier() {
  wl_display* display = wl_display_connect(nullptr);
  if (display == nullptr) {
    return false;
  }

  wl_registry* registry = wl_display_get_registry(display);
  if (registry == nullptr) {
    wl_display_disconnect(display);
    return false;
  }

  bool detected = false;
  wl_registry_add_listener(registry, &kRegistryListener, &detected);
  if (wl_display_roundtrip(display) < 0) {
    detected = false;
  }
  wl_registry_destroy(registry);
  wl_display_disconnect(display);
  return detected;
}

}  // namespace

bool IsGxdeWlcom() {
  static const bool detected = !qEnvironmentVariable("WAYLAND_DISPLAY")
      .isEmpty() && ProbeGxdeIdentifier();
  return detected;
}

}  // namespace utils
}  // namespace mail
}  // namespace gxde
