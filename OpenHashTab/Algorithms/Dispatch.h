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
#include "HashAlgorithm.h"

#if defined(_M_IX86)
extern "C" const HashAlgorithm* get_algorithms_x86();
#elif defined(_M_X64)
extern "C" const HashAlgorithm* get_algorithms_v1();
extern "C" const HashAlgorithm* get_algorithms_v2();
extern "C" const HashAlgorithm* get_algorithms_v3();
extern "C" const HashAlgorithm* get_algorithms_v4();
#elif defined(_M_ARM64)
extern "C" const HashAlgorithm* get_algorithms_arm64();
#else
#error "Unsupported architecture"
#endif
