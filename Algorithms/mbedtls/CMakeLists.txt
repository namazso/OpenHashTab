add_library(mbedtls_${ALGORITHMS_LEVEL} OBJECT
        mbedtls/library/md2.c
        mbedtls/library/md4.c
        mbedtls/library/md5.c
        mbedtls/library/platform_util.c
        mbedtls/library/ripemd160.c
        mbedtls/library/sha1.c
        mbedtls/library/sha256.c
        mbedtls/library/sha512.c
        )

target_include_directories(mbedtls_${ALGORITHMS_LEVEL} PUBLIC mbedtls/include ${CMAKE_CURRENT_SOURCE_DIR})

target_compile_definitions(mbedtls_${ALGORITHMS_LEVEL} PUBLIC MBEDTLS_CONFIG_FILE="mbedtls_config.h")
