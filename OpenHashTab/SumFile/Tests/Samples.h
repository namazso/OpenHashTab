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
#include <string>

// Digests of the empty input, and of "hello" for those named so
namespace test {
  inline const std::string k_crc32 = "00000000";
  inline const std::string k_crc32_hello = "3610a686";
  inline const std::string k_md4 = "31d6cfe0d16ae931b73c59d7e0c089c0";
  inline const std::string k_md5 = "d41d8cd98f00b204e9800998ecf8427e";
  inline const std::string k_md5_hello = "5d41402abc4b2a76b9719d911017c592";
  inline const std::string k_sha1 = "da39a3ee5e6b4b0d3255bfef95601890afd80709";
  inline const std::string k_sha1_hello = "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d";
  inline const std::string k_ripemd160 = "9c1185a5c5e9fc54612808977ee8f548b2258d31";
  inline const std::string k_tth = "5d9ed00a030e638bdb753a6a24fb900e5a63b8e73e6c25b6";
  inline const std::string k_sha224 = "d14a028c2a3a2bc9476102bb288234c415a2b01f828ea62ac5b3e42f";
  inline const std::string k_sha256 = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
  inline const std::string k_sha256_hello = "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824";
  inline const std::string k_sha3_256 = "a7ffc6f8bf1ed76651c14756a061d662f580ff4de43b49fa82d80a4b80f8434a";
  inline const std::string k_sha384 =
    "38b060a751ac96384cd9327eb1b1e36a21fdb71114be07434c0cc7bf63f6e1da274edebfe76f65fbd51ad2f14898b95b";
  inline const std::string k_sha512 =
    "cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce"
    "47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e";
  inline const std::string k_blake2b =
    "786a02f742015903c6c6fd852552d272912f4740e15847618a86e217f71f5419"
    "d25e1031afee585313896444934eb04b903a685b1448b755d56f701afe9be2ce";

  // The same digests in the other encodings
  inline const std::string k_sha1_base32 = "3I42H3S6NNFQ2MSVX7XZKYAYSCX5QBYJ";
  inline const std::string k_tth_base32 = "LWPNACQDBZRYXW3VHJVCJ64QBZNGHOHHHZWCLNQ";
  inline const std::string k_md5_base32 = "2QOYZWMPACZAJ2MABGMOZ6CCPY======";
  inline const std::string k_crc32_hello_base64 = "NhCmhg==";
  inline const std::string k_md5_hello_base64 = "XUFAKrxLKna5cZ2REBfFkg==";
  inline const std::string k_sha1_base64 = "2jmj7l5rSw0yVb/vlWAYkK/YBwk=";
  inline const std::string k_sha256_base64 = "47DEQpj8HBSa+/TImW+5JCeuQeRkm5NMpJWZG3hSuFU=";
  inline const std::string k_sha256_base64url = "47DEQpj8HBSa-_TImW-5JCeuQeRkm5NMpJWZG3hSuFU";
  inline const std::string k_sha384_base64 = "OLBgp1GsljhM2TJ+sbHjaiH9txEUvgdDTAzHv2P24donTt6/529l+9Ua0vFImLlb";
  inline const std::string k_sha512_base64 =
    "z4PhNX7vuL3xVChQ1m2AB9Yg5AULVxXcg/SpIdNs6c5H0NE8XYXysP+DGNKHfuwvY7kxvUdBeoGlODJ6+SfaPg==";

  inline std::string Upper(std::string text) {
    for (auto& c : text)
      if (c >= 'a' && c <= 'z')
        c = static_cast<char>(c - 'a' + 'A');
    return text;
  }
} // namespace test
