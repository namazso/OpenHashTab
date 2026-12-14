//    Copyright 2019-2025 namazso <admin@namazso.eu>
//    This file is part of OpenHashTab.
//
//    OpenHashTab is free software: you can redistribute it and/or modify
//    it under the terms of the GNU General Public License as published by
//    the Free Software Foundation, either version 3 of the License, or
//    (at your option) any later version.
//
//    OpenHashTab is distributed in the hope that it will be useful,
//    but WITHOUT ANY WARRANTY; without even the implied warranty of
//    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//    GNU General Public License for more details.
//
//    You should have received a copy of the GNU General Public License
//    along with OpenHashTab.  If not, see <https://www.gnu.org/licenses/>.
#include "AlgorithmSelection.h"

#include <algorithm>

void EnableBySize(HashAlgorithm::Selection& algorithms, const DigestSizes& sizes) {
  for (const auto& algorithm : HashAlgorithm::All())
    if (sizes.Contains(algorithm.digest_size))
      algorithms[algorithm.id] = true;
}

HashAlgorithm::Selection AutoEnable(
  HashAlgorithm::Selection algorithms,
  const DigestSizes& found,
  const AutoEnableOptions& options
) {
  auto wanted = found;
  if (options.if_none)
    for (const auto& algorithm : HashAlgorithm::All())
      if (algorithms[algorithm.id])
        wanted.Remove(algorithm.digest_size);

  const auto is_wanted = [&](const HashAlgorithm& algorithm) { return wanted.Contains(algorithm.digest_size); };
  if (std::ranges::none_of(HashAlgorithm::All(), is_wanted))
    return algorithms;

  if (options.exclusive)
    for (const auto& algorithm : HashAlgorithm::All())
      if (!found.Contains(algorithm.digest_size))
        algorithms[algorithm.id] = false;
  EnableBySize(algorithms, wanted);
  return algorithms;
}
