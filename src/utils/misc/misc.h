/* Copyright (C) 2026 CharOfString <root@charofstring.cc>
 *
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, version 3.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 * FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
 * details.
 *
 * You should have received a copy of the GNU General Public License along with
 * this program. If not, see <https://www.gnu.org/licenses/>.
 * -----------------------------------------------------------------------------
 * Handful miscellaneous utilities.
 */

#ifndef SRC_UTILS_MISC_MISC_H_
#define SRC_UTILS_MISC_MISC_H_

#include <vector>

namespace gxde {
namespace mail {
namespace utils {

class Misc {
 public:
  template <typename T>
  static bool VectorContains(const std::vector<T>& target_vector,
      const T& item);
};

}  // namespace utils
}  // namespace mail
}  // namespace gxde

#endif  // SRC_UTILS_MISC_MISC_H_
