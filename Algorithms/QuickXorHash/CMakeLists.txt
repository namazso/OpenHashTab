add_library(QuickXorHash_${ALGORITHMS_LEVEL} OBJECT QuickXorHash/quickxorhash.c)

target_include_directories(QuickXorHash_${ALGORITHMS_LEVEL} PUBLIC QuickXorHash)
