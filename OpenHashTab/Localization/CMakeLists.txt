# Copyright 2019-2025 namazso <admin@namazso.eu>
# This file is part of OpenHashTab.
#
# OpenHashTab is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# OpenHashTab is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with OpenHashTab.  If not, see <https://www.gnu.org/licenses/>.

function(sanitize_string IN_VAR OUT_VAR)
    set(OUT "")
    string(LENGTH "${IN_VAR}" LEN)
    math(EXPR MAX "${LEN} - 1")

    foreach (IDX RANGE ${MAX})
        string(SUBSTRING "${IN_VAR}" ${IDX} "1" CHAR)
        string(HEX "${CHAR}" HEXCHAR)
        if ("${HEXCHAR}" MATCHES "[0-7].")
            set(CHAR "\\x${HEXCHAR}")
        endif ()
        string(APPEND OUT "${CHAR}")
    endforeach ()

    set(${OUT_VAR} "${OUT}" PARENT_SCOPE)
endfunction()

set(STRINGS_FILE "${CMAKE_CURRENT_SOURCE_DIR}/strings.json")

# The locale that has to have every string. It is the first one in k_locales.
set(DEFAULT_LOCALE "en")

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${STRINGS_FILE}")

file(READ "${STRINGS_FILE}" STRINGS_JSON)
string(JSON KEY_COUNT LENGTH "${STRINGS_JSON}")
math(EXPR KEY_MAX "${KEY_COUNT} - 1")

set(LOCALES "${DEFAULT_LOCALE}")

foreach (KEY_IDX RANGE ${KEY_MAX})
    string(JSON KEY MEMBER "${STRINGS_JSON}" ${KEY_IDX})
    string(JSON STRINGS GET "${STRINGS_JSON}" "${KEY}" strings)

    string(JSON DEFAULT_VALUE ERROR_VARIABLE VALUE_ERROR GET "${STRINGS}" "${DEFAULT_LOCALE}")
    if ((NOT "${VALUE_ERROR}" STREQUAL "NOTFOUND") OR ("${DEFAULT_VALUE}" STREQUAL ""))
        message(FATAL_ERROR "${STRINGS_FILE}: ${KEY} has no ${DEFAULT_LOCALE} string")
    endif ()

    string(JSON LOCALE_COUNT LENGTH "${STRINGS}")
    math(EXPR LOCALE_MAX "${LOCALE_COUNT} - 1")
    foreach (LOCALE_IDX RANGE ${LOCALE_MAX})
        string(JSON LOCALE MEMBER "${STRINGS}" ${LOCALE_IDX})
        # Windows language names only have this shape, so anything else would never be picked.
        if (NOT "${LOCALE}" MATCHES "^[A-Za-z0-9]+(-[A-Za-z0-9]+)*$")
            message(FATAL_ERROR "${STRINGS_FILE}: ${KEY} has a string for \"${LOCALE}\", which is not a language name like en-US")
        endif ()

        string(JSON VALUE GET "${STRINGS}" "${LOCALE}")
        # An empty string stands for a missing translation.
        if (NOT "${VALUE}" STREQUAL "")
            sanitize_string("${VALUE}" VALUE)
            list(APPEND LOCALES "${LOCALE}")
            string(APPEND CASES_${LOCALE} "  case IDS_${KEY}:\n    return L\"${VALUE}\";\n")
        endif ()
    endforeach ()
endforeach ()

list(REMOVE_DUPLICATES LOCALES)

set(LOCALE_INCLUDE_CONTENT "")
set(LOCALE_TABLE "")

foreach (LOCALE ${LOCALES})
    string(MAKE_C_IDENTIFIER "${LOCALE}" IDENTIFIER)
    string(APPEND LOCALE_INCLUDE_CONTENT "static constexpr const wchar_t* strings_${IDENTIFIER}(UINT id) {\n  switch (id) {\n${CASES_${LOCALE}}  default:\n    return nullptr;\n  }\n}\n\n")
    string(APPEND LOCALE_TABLE "  {L\"${LOCALE}\", strings_${IDENTIFIER}},\n")
endforeach ()

string(APPEND LOCALE_INCLUDE_CONTENT "static constexpr Locale k_locales[] = {\n${LOCALE_TABLE}};\n")

set(LOCALE_INCLUDE_DIR "${CMAKE_CURRENT_BINARY_DIR}/locale")

file(CONFIGURE OUTPUT "${LOCALE_INCLUDE_DIR}/Localization.inc" CONTENT "${LOCALE_INCLUDE_CONTENT}" @ONLY)

add_library(Localization INTERFACE)

target_include_directories(Localization INTERFACE "${LOCALE_INCLUDE_DIR}")
