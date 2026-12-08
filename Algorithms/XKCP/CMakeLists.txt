set(CMAKE_C_STANDARD 11)

set(LIB ${xkcp_SOURCE_DIR}/lib)

set(FILES
        ${LIB}/high/KangarooTwelve/KangarooTwelve.c
        ${LIB}/high/Keccak/FIPS202/KeccakHash.c
        ${LIB}/high/Keccak/KeccakSponge.c
        ${LIB}/high/Keccak/SP800-185/SP800-185.c
        ${LIB}/high/TurboSHAKE/TurboSHAKE.c
        )

set(INCLUDES
        ${LIB}/common
        ${LIB}/high/common
        ${LIB}/high/KangarooTwelve
        ${LIB}/high/Keccak
        ${LIB}/high/Keccak/FIPS202
        ${LIB}/high/Keccak/SP800-185
        ${LIB}/high/TurboSHAKE
        ${LIB}/low/common
        ${LIB}/low/KeccakP-1600/common
        )

set(DEFINITIONS XKCP_has_KeccakP1600)

# The parallel permutations are optional, the high level code is serial without them.
if (ALGORITHMS_LEVEL STREQUAL "v4")
    list(APPEND FILES
            ${LIB}/low/KeccakP-1600/AVX512/C/KeccakP-1600-AVX512.c
            ${LIB}/low/KeccakP-1600-times2/AVX512/KeccakP-1600-times2-AVX512.c
            ${LIB}/low/KeccakP-1600-times4/AVX512/KeccakP-1600-times4-AVX512.c
            ${LIB}/low/KeccakP-1600-times8/AVX512/KeccakP-1600-times8-AVX512.c
            )
    list(APPEND INCLUDES
            ${LIB}/low/KeccakP-1600/AVX512/C
            ${LIB}/low/KeccakP-1600-times2/AVX512
            ${LIB}/low/KeccakP-1600-times2/AVX512/SnP
            ${LIB}/low/KeccakP-1600-times4/AVX512
            ${LIB}/low/KeccakP-1600-times4/AVX512/SnP
            ${LIB}/low/KeccakP-1600-times8/AVX512
            ${LIB}/low/KeccakP-1600-times8/AVX512/SnP
            )
    list(APPEND DEFINITIONS
            XKCP_has_KeccakP1600times2
            XKCP_has_KeccakP1600times4
            XKCP_has_KeccakP1600times8
            )
else ()
    list(APPEND FILES ${LIB}/low/KeccakP-1600/plain-64bits/KeccakP-1600-opt64.c)
    list(APPEND INCLUDES
            ${LIB}/low/KeccakP-1600/plain-64bits
            ${LIB}/low/KeccakP-1600/plain-64bits/SnP
            )
endif ()

if (ALGORITHMS_LEVEL MATCHES "^(v2|v3)$")
    list(APPEND FILES ${LIB}/low/KeccakP-1600-times2/SIMD128/KeccakP-1600-times2-SIMD128.c)
    list(APPEND INCLUDES
            ${LIB}/low/KeccakP-1600-times2/SIMD128
            ${LIB}/low/KeccakP-1600-times2/SIMD128/SnP
            )
    list(APPEND DEFINITIONS XKCP_has_KeccakP1600times2)
endif ()

if (ALGORITHMS_LEVEL STREQUAL "v3")
    list(APPEND FILES ${LIB}/low/KeccakP-1600-times4/AVX2/KeccakP-1600-times4-AVX2.c)
    list(APPEND INCLUDES
            ${LIB}/low/KeccakP-1600-times4/AVX2
            ${LIB}/low/KeccakP-1600-times4/AVX2/SnP
            )
    list(APPEND DEFINITIONS XKCP_has_KeccakP1600times4)
endif ()

add_library(XKCP_${ALGORITHMS_LEVEL} OBJECT ${FILES})

# config.h is empty, the definitions configure the library instead.
target_include_directories(XKCP_${ALGORITHMS_LEVEL} PUBLIC ${INCLUDES} ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(XKCP_${ALGORITHMS_LEVEL} PUBLIC ${DEFINITIONS})
