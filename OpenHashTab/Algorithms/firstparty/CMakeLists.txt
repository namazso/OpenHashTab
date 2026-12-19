add_library(firstparty_${ALGORITHMS_LEVEL} OBJECT
        bittorrentv2.cpp
        blake2.cpp
        cksum.cpp
        crc32.cpp
        crc64.cpp
        fletcher.cpp
        haval.cpp
        md2.cpp
        mdc2.cpp
        quickxorhash.cpp
        ripemd160.cpp
        sha0.cpp
        skein.cpp
        sm3.cpp
        snefru.cpp
        streebog.cpp
        tiger.cpp
        whirlpool.cpp
        )

target_compile_options(firstparty_${ALGORITHMS_LEVEL} PRIVATE ${WARNING_OPTIONS})

target_link_libraries(firstparty_${ALGORITHMS_LEVEL} PRIVATE crypto)
