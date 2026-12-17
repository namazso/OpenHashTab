add_library(firstparty_${ALGORITHMS_LEVEL} OBJECT
        bittorrentv2.cpp
        blake2.cpp
        crc32.cpp
        crc64.cpp
        quickxorhash.cpp
        ripemd160.cpp
        streebog.cpp
        )

target_compile_options(firstparty_${ALGORITHMS_LEVEL} PRIVATE ${WARNING_OPTIONS})

target_link_libraries(firstparty_${ALGORITHMS_LEVEL} PRIVATE crypto)
