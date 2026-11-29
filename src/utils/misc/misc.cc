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

#include <algorithm>
#include <ranges>
#include <vector>

#include "src/utils/misc/misc.h"

namespace gxde {
namespace mail {
namespace utils {

/**
 * @brief Finds if an element is in vector.
 * @tparam T Any type preferred.
 * @param target_vector The target vector.
 * @param item          The item to find.
 * @return @c true if the item is in the vector and @c false otherwise.
 */
template <typename T>
bool Misc::VectorContains(const std::vector<T>& target_vector, const T& item) {
  return std::find(target_vector.begin(), target_vector.end(),
      item) != target_vector.end();
}

}  // namespace utils
}  // namespace mail
}  // namespace gxde
