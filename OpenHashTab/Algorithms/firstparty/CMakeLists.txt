add_library(firstparty_${ALGORITHMS_LEVEL} OBJECT
        blake2sp.cpp
        crc32.cpp
        crc64.cpp
        quickxorhash.cpp
        ripemd160.cpp
        streebog.cpp
        )

target_compile_options(firstparty_${ALGORITHMS_LEVEL} PRIVATE ${WARNING_OPTIONS})
