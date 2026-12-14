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
#pragma once
#include <phnt_windows.h>

#include <phnt.h>

#include <HashAlgorithm.h>
#include <HashEngine.h>
#include <Verify.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iosfwd>
#include <string>
#include <utility>

// GTest printer (ADL).
void PrintTo(const Verification& verification, std::ostream* out);

namespace test {
  // Builds Digests filled with one repeated byte per algorithm.
  engine::Digests Digests(std::initializer_list<std::pair<HashAlgorithm::Id, uint8_t>> filled);

  // Hex string of byte repeated size times.
  std::string Hex(uint8_t byte, size_t size, bool upper = false);

  Verification Matched(std::initializer_list<HashAlgorithm::Id> algorithms, bool mismatched = false);

  HashAlgorithm::Selection Selection(std::initializer_list<HashAlgorithm::Id> algorithms);
} // namespace test
