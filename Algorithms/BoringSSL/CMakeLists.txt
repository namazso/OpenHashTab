include(FetchContent)

FetchContent_Declare(
        boringssl
        URL https://github.com/google/boringssl/releases/download/0.20261105.0/boringssl-0.20261105.0.tar.gz
        URL_HASH SHA256=2df2b287f3406a3d2f7f51dccb82cffbddf6cf981811e8edcfffe8fbf02c3ac4
        EXCLUDE_FROM_ALL
        SYSTEM
)

set(BUILD_TESTING OFF)

FetchContent_MakeAvailable(boringssl)
