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
#include "Harness.h"

using namespace test;

namespace {
  using enum HashAlgorithm::Id;

  struct Vector {
    HashAlgorithm::Id algorithm;
    std::string_view input;
    std::string_view digest;
  };

  constexpr std::string_view k_alphabet = "abcdefghijklmnopqrstuvwxyz";
  constexpr std::string_view k_alphanumeric = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
  constexpr std::string_view k_digits = "12345678901234567890123456789012345678901234567890123456789012345678901234567890";
  constexpr std::string_view k_two_blocks = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";

  // Test vectors from specs, reference implementations, cksum, openssl, PHP, and rhash.
  // clang-format off
  constexpr Vector k_vectors[] = {
    {Cksum, "", "ffffffff"},
    {Cksum, "a", "48c279fe"},
    {Cksum, "123456789", "377a6011"},
    {Cksum, k_digits, "73a0b3a8"},

    {Adler32, "", "00000001"},
    {Adler32, "abc", "024d0127"},
    {Adler32, "Wikipedia", "11e60398"},
    {Adler32, k_digits, "97b61069"},

    {Fletcher32, "", "00000000"},
    {Fletcher32, "abcde", "f04fc729"},
    {Fletcher32, "abcdef", "56502d2a"},
    {Fletcher32, "abcdefgh", "ebe19591"},
    {Fletcher32, k_digits, "39cb2850"},

    {Fletcher64, "", "0000000000000000"},
    {Fletcher64, "abcde", "c8c6c527646362c6"},
    {Fletcher64, "abcdef", "c8c72b276463c8c6"},
    {Fletcher64, "abcdefgh", "312e2b28cccac8c6"},
    {Fletcher64, k_digits, "fb7cab7c14281428"},

    {Md2, "", "8350e5a3e24c153df2275c9f80692773"},
    {Md2, "a", "32ec01ec4a6dac72c0ab96fb34c0b5d1"},
    {Md2, "abc", "da853b0d3f88d99b30283a69e6ded6bb"},
    {Md2, "message digest", "ab4f496bfb2a530b219ff33031fe06b0"},
    {Md2, k_alphabet, "4e8ddff3650292ab5a4108c3aa47940b"},
    {Md2, k_alphanumeric, "da33def2a42df13975352846c30338cd"},
    {Md2, k_digits, "d5976f79d83d3a0dc9806c3c66f3efd8"},

    {Sha0, "", "f96cea198ad1dd5617ac084a3d92c6107708c0ef"},
    {Sha0, "abc", "0164b8a914cd2a5e74c4f7ff082c4d97f1edf880"},
    {Sha0, k_two_blocks, "d2516ee1acfa5baf33dfc1c471e438449ef134c8"},

    {Sm3, "", "1ab21d8355cfa17f8e61194831e81a8f22bec8c728fefb747ed035eb5082aa2b"},
    {Sm3, "abc", "66c7f0f462eeedd9d1f2d46bdc10e4e24167c4875cf2f7a2297da02b8f4ba8e0"},
    {Sm3, "abcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcd", "debe9ff92275b8a138604889c18e5a4d6fdb70e5387e5765293dcba39c0c5732"},
    {Sm3, k_digits, "ad81805321f3e69d251235bf886a564844873b56dd7dde400f055b7dde39307a"},

    {Tiger, "", "3293ac630c13f0245f92bbb1766e16167a4e58492dde73f3"},
    {Tiger, "abc", "2aab1484e8c158f2bfb8c5ff41b57a525129131c957b5f93"},
    {Tiger, "Tiger", "dd00230799f5009fec6debc838bb6a27df2b9d6f110c7937"},
    {Tiger, "hello", "2cfd7f6f336288a7f2741b9bf874388a54026639cadb7bf2"},
    {Tiger, k_digits, "1c14795529fd9f207a958f84c52f11e887fa0cabdfd91bfd"},

    {Whirlpool, "", "19fa61d75522a4669b44e39c1d2e1726c530232130d407f89afee0964997f7a73e83be698b288febcf88e3e03c4f0757ea8964e59b63d93708b138cc42a66eb3"},
    {Whirlpool, "a", "8aca2602792aec6f11a67206531fb7d7f0dff59413145e6973c45001d0087b42d11bc645413aeff63a42391a39145a591a92200d560195e53b478584fdae231a"},
    {Whirlpool, "abc", "4e2448a4c6f486bb16b6562c73b4020bf3043e3a731bce721ae1b303d97e6d4c7181eebdb6c57e277d0e34957114cbd6c797fc9d95d8b582d225292076d4eef5"},
    {Whirlpool, "message digest", "378c84a4126e2dc6e56dcc7458377aac838d00032230f53ce1f5700c0ffb4d3b8421557659ef55c106b4b52ac5a4aaa692ed920052838f3362e86dbd37a8903e"},
    {Whirlpool, k_alphabet, "f1d754662636ffe92c82ebb9212a484a8d38631ead4238f5442ee13b8054e41b08bf2a9251c30b6a0b8aae86177ab4a6f68f673e7207865d5d9819a3dba4eb3b"},
    {Whirlpool, k_alphanumeric, "dc37e008cf9ee69bf11f00ed9aba26901dd7c28cdec066cc6af42e40f82f3a1e08eba26629129d8fb7cb57211b9281a65517cc879d7b962142c65f5a7af01467"},
    {Whirlpool, k_digits, "466ef18babb0154d25b9d38a6414f5c08784372bccb204d6549c4afadb6014294d5bd8df2a6c44e538cd047b2681a51a2c60481e88c5a20b2c2a80cf3a9a083b"},

    {Snefru128, "", "8617f366566a011837f4fb4ba5bedea2"},
    {Snefru128, "hello", "bdee67c258643765ac85389eccf8641f"},

    {Snefru256, "", "8617f366566a011837f4fb4ba5bedea2b892f3ed8b894023d16ae344b2be5881"},
    {Snefru256, "abc", "7d033205647a2af3dc8339f6cb25643c33ebc622d32979c4b612b02c4903031b"},
    {Snefru256, "hello", "7c5f22b1a92d9470efea37ec6ed00b2357a4ce3c41aa6e28e3b84057465dbb56"},
    {Snefru256, k_digits, "d5fce38a152a2d9b83ab44c29306ee45ab0aed0e38c957ec431dab6ed6bb71b8"},

    {Haval128_3, "", "c68f39913f901f3ddf44c707357a7d70"},
    {Haval128_3, "abc", "9e40ed883fb63e985d299b40cda2b8f2"},
    {Haval128_3, k_alphanumeric, "de5eb3f7d9eb08fae7a07d68e3047ec6"},
    {Haval128_3, k_digits, "d15c566b5c1b84928236ca065565208f"},

    {Haval256_3, "", "4f6938531f0bc8991f62da7bbd6f7de3fad44562b8c6f4ebf146d5b4e46f7c17"},
    {Haval256_3, "abc", "8699f1e3384d05b2a84b032693e2b6f46df85a13a50d93808d6874bb8fb9e86c"},
    {Haval256_3, k_alphanumeric, "899397d96489281e9e76d5e65abab751f312e06c06c07c9c1d42abd31bb6a404"},
    {Haval256_3, k_digits, "29911201fc26e68ddfedd0fd5172c0af1f05b0a7ae2f027a04cbceb3be69f632"},

    {Haval256_5, "", "be417bb4dd5cfb76c7126f4f8eeb1553a449039307b1a3cd451dbfdc0fbbe330"},
    {Haval256_5, "abc", "976cd6254c337969e5913b158392a2921af16fca51f5601d486e0a9de01156e7"},
    {Haval256_5, k_alphabet, "c9c7d8afa159fd9e965cb83ff5ee6f58aeda352c0eff005548153a61551c38ee"},
    {Haval256_5, k_alphanumeric, "b45cb6e62f2b1320e4f8f1b0b273d45add47c321fd23999dcf403ac37636d963"},
    {Haval256_5, k_digits, "68e57a72ad513af517469a96a0073ce212b42e772671687de3dfce4ff8cde9bf"},

    {Skein256, "", "c8877087da56e072870daa843f176e9453115929094c3a40c463a196c29bf7ba"},
    {Skein256, "\xFF", "0b98dcd198ea0e50a7a244c444e25c23da30c10fc9a1f270a6637f1f34e67ed2"},
    {Skein256, "abc", "258bdec343b9fde1639221a5ae0144a96e552e5288753c5fec76c05fc2fc1870"},
    {Skein256, k_digits, "4def7a7e5464a140ae9c3a80279fbebce4bd00f9faad819ab7e001512f67a10d"},

    {Skein512, "", "bc5b4c50925519c290cc634277ae3d6257212395cba733bbad37a4af0fa06af41fca7903d06564fea7a2d3730dbdb80c1f85562dfcc070334ea4d1d9e72cba7a"},
    {Skein512, "\xFF", "71b7bce6fe6452227b9ced6014249e5bf9a9754c3ad618ccc4e0aae16b316cc8ca698d864307ed3e80b6ef1570812ac5272dc409b5a012df2a579102f340617a"},
    {Skein512, "abc", "8f5dd9ec798152668e35129496b029a960c9a9b88662f7f9482f110b31f9f93893ecfb25c009baad9e46737197d5630379816a886aa05526d3a70df272d96e75"},
    {Skein512, k_digits, "2ca9fcffb3456f297d1b5f407014ecb856f0baac8eb540f534b1f187196f21e88f31103128c2f03fcc9857d7a58eb66f9525e2302d88833ee069295537a434ce"},

    {Skein1024, "", "0fff9563bb3279289227ac77d319b6fff8d7e9f09da1247b72a0a265cd6d2a62645ad547ed8193db48cff847c06494a03f55666d3b47eb4c20456c9373c86297d630d5578ebd34cb40991578f9f52b18003efa35d3da6553ff35db91b81ab890bec1b189b7f52cb2a783ebb7d823d725b0b4a71f6824e88f68f982eefc6d19c6"},
    {Skein1024, "\xFF", "e62c05802ea0152407cdd8787fda9e35703de862a4fbc119cff8590afe79250bccc8b3faf1bd2422ab5c0d263fb2f8afb3f796f048000381531b6f00d85161bc0fff4bef2486b1ebcd3773fabf50ad4ad5639af9040e3f29c6c931301bf79832e9da09857e831e82ef8b4691c235656515d437d2bda33bcec001c67ffde15ba8"},
    {Skein1024, "abc", "35a599a0f91abcdb4cb73c19b8cb8d947742d82c309137a7caed29e8e0a2ca7a9ff9a90c34c1908cc7e7fd99bb15032fb86e76df21b72628399b5f7c3cc209d7bb31c99cd4e19465622a049afbb87c03b5ce3888d17e6e667279ec0aa9b3e2712624c01b5f5bbe1a564220bdcf6990af0c2539019f313fdd7406cca3892a1f1f"},
    {Skein1024, k_digits, "cf21a613620e6c119eca31fdfaad449a8e02f95ca256c21d2a105f8e4157048f9fe1e897893ea18b64e0e37cb07d5ac947f27ba544caf7cbc1ad094e675aed77a366270f7eb7f46543bccfa61c526fd628408058ed00ed566ac35a9761d002e629c4fb0d430b2f4ad016fcc49c44d2981c4002da0eecc42144160e2eaea4855a"},

    {Mdc2, "", "52525252525252522525252525252525"},
    {Mdc2, "abc", "3ff42120ee863f5d910cf2ee5064f82f"},
    {Mdc2, "Now is the time for all ", "42e50cd224baceba760bdd2bd409281a"},
    {Mdc2, k_digits, "037a146ac6f4b6d901db76d4cdc6067c"},
  };

  // 1,000,000 'a' bytes to exercise bulk paths.
  constexpr Vector k_million_a[] = {
    {Cksum, {}, "cac55e1f"},
    {Adler32, {}, "15d870f9"},
    {Fletcher32, {}, "e1e11414"},
    {Fletcher64, {}, "fafafafa0a0a0a0a"},
    {Md2, {}, "8c0a09ff1216ecaf95c8130953c62efd"},
    {Sha0, {}, "3232affa48628a26653b5aaa44541fd90d690603"},
    {Sm3, {}, "c8aaf89429554029e231941a2acc0ad61ff2a5acd8fadd25847a3a732b3b02c3"},
    {Tiger, {}, "6db0e2729cbead93d715c6a7d36302e9b3cee0d2bc314b41"},
    {Whirlpool, {}, "0c99005beb57eff50a7cf005560ddf5d29057fd86b20bfd62deca0f1ccea4af51fc15490eddc47af32bb2b66c34ff9ad8c6008ad677f77126953b226e4ed8b01"},
    {Snefru256, {}, "4a02811f28c121f2162abb251a01a2a58e6cfc27534aab10ea6af0a8df17ffbf"},
    {Haval128_3, {}, "8beaa7dd5bb591c8009e429d79041813"},
    {Haval256_3, {}, "4deeabd6891d95e5b740be70531ce1cb70866d12602c0656644afb0003b69062"},
    {Haval256_5, {}, "3f2be6dd53dc7944290e8939192bcccc8077c99b622e0c20355942dd6a4ec009"},
    {Skein256, {}, "570c70901e31994c1f7b960f3fbdcf8db003e533396d48389f46d37c3ed14738"},
    {Skein512, {}, "c9d41b77b77b77e954284185af682a5a8b25b9d31e6d58eb9fd329f5bcca34d7b285ab130a9c14c872192bcdf2b67d883280a754acba942a7cf448e841a74ed2"},
    {Skein1024, {}, "6cb2954aeddedc5067008db1945333bd9cfe9e46c1075723cb57c56c1cc376a8ce4da195f42e01bc0098b4817ab686b981c937e0537e11eddf62f04422ae6f1eda87ef09299d87852faf89b6cae3d36e63914069806f823bbce436b3c5f4ab6c8aa69316467c59a1cbdbc35dd97440323c4c70ef17fb1bfcfc4ef6e3e1d7a260"},
    {Mdc2, {}, "14c520fc55391252dfcc66ee88c283cf"},
  };
  // clang-format on

  TEST(Vectors, Known) {
    for (const auto& level : Levels())
      for (const auto& [id, input, digest] : k_vectors)
        EXPECT_EQ(Hash(level.algorithms[id], input), digest) << level.name << ": " << level.algorithms[id].name << " of \"" << input << "\"";
  }

  TEST(Vectors, MillionA) {
    const std::string input(1000000, 'a');
    for (const auto& level : Levels())
      for (const auto& vector : k_million_a)
        EXPECT_EQ(Hash(level.algorithms[vector.algorithm], input), vector.digest) << level.name << ": " << level.algorithms[vector.algorithm].name;
  }
} // namespace
