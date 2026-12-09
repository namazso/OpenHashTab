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

// What the tools print, as it was captured from them. The files they were run on are a.txt and dir\naïve файл.bin,
// which both are "hello", b c.txt, which is "world", and an empty one in two folders with long names. They were in
// C:\hashes, which was the current directory.

using namespace test;

namespace {
  using A = Algorithm;

  void TestPowerShell() {
    Accept(
      "Windows PowerShell: Get-FileHash a.txt > x",
      "\n"
      "Algorithm       Hash                                                                   Path                            \n"
      "---------       ----                                                                   ----                            \n"
      "SHA256          2CF24DBA5FB0A30E26E83B2AC5B9E29E1B161E5C1FA7425E73043362938B9824       C:\\hashes\\a.txt                 \n"
      "\n"
      "\n",
      Format::Table,
      Sum{"C:\\hashes\\a.txt", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"}
    );

    Accept(
      "Windows PowerShell: Get-ChildItem -Recurse -File | Get-FileHash > x",
      "\n"
      "Algorithm       Hash                                                                   Path                            \n"
      "---------       ----                                                                   ----                            \n"
      "SHA256          2CF24DBA5FB0A30E26E83B2AC5B9E29E1B161E5C1FA7425E73043362938B9824       C:\\hashes\\a.txt                 \n"
      "SHA256          486EA46224D1BB4FB680F34F7C9AD96A8F24EC88BE73EA8E5A6C65260E9CB8A7       C:\\hashes\\b c.txt               \n"
      "SHA256          E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855       C:\\hashes\\a folder with quite...\n"
      "SHA256          2CF24DBA5FB0A30E26E83B2AC5B9E29E1B161E5C1FA7425E73043362938B9824       C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin    \n"
      "\n"
      "\n",
      Format::Table,
      Sum{"C:\\hashes\\a.txt", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"},
      Sum{"C:\\hashes\\b c.txt", A::Sha256, "486ea46224d1bb4fb680f34f7c9ad96a8f24ec88be73ea8e5a6c65260e9cb8a7"},
      Sum{"", A::Sha256, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
      Sum{"C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"}
    );

    Accept(
      "Windows PowerShell: Get-FileHash a.txt, \"b c.txt\" -Algorithm MD5 > x",
      "\n"
      "Algorithm       Hash                                                                   Path                            \n"
      "---------       ----                                                                   ----                            \n"
      "MD5             5D41402ABC4B2A76B9719D911017C592                                       C:\\hashes\\a.txt                 \n"
      "MD5             7D793037A0760186574B0282F2F435E7                                       C:\\hashes\\b c.txt               \n"
      "\n"
      "\n",
      Format::Table,
      Sum{"C:\\hashes\\a.txt", A::Md5, "5d41402abc4b2a76b9719d911017c592"},
      Sum{"C:\\hashes\\b c.txt", A::Md5, "7d793037a0760186574b0282f2f435e7"}
    );

    Reject(
      "Windows PowerShell: Get-ChildItem -Recurse -File | Get-FileHash -Algorithm SHA512 > x",
      "\n"
      "Algorithm       Hash                                                                   Path                            \n"
      "---------       ----                                                                   ----                            \n"
      "SHA512          9B71D224BD62F3785D96D46AD3EA3D73319BFBC2890CAADAE2DFF72519673CA7232... C:\\hashes\\a.txt                 \n"
      "SHA512          11853DF40F4B2B919D3815F64792E58D08663767A494BCBB38C0B2389D9140BBB17... C:\\hashes\\b c.txt               \n"
      "SHA512          CF83E1357EEFB8BDF1542850D66D8007D620E4050B5715DC83F4A921D36CE9CE47D... C:\\hashes\\a folder with quite...\n"
      "SHA512          9B71D224BD62F3785D96D46AD3EA3D73319BFBC2890CAADAE2DFF72519673CA7232... C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin    \n"
      "\n"
      "\n"
    );

    Accept(
      "Windows PowerShell: ... | Get-FileHash | Select-Object Hash, Path | Format-Table -AutoSize > x",
      "\n"
      "Hash                                                             Path                                                  \n"
      "----                                                             ----                                                  \n"
      "2CF24DBA5FB0A30E26E83B2AC5B9E29E1B161E5C1FA7425E73043362938B9824 C:\\hashes\\a.txt                                       \n"
      "486EA46224D1BB4FB680F34F7C9AD96A8F24EC88BE73EA8E5A6C65260E9CB8A7 C:\\hashes\\b c.txt                                     \n"
      "E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855 C:\\hashes\\a folder with quite a long name\\another f...\n"
      "2CF24DBA5FB0A30E26E83B2AC5B9E29E1B161E5C1FA7425E73043362938B9824 C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin                          \n"
      "\n"
      "\n",
      Format::Table,
      Sum{"C:\\hashes\\a.txt", A::Unknown, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"},
      Sum{"C:\\hashes\\b c.txt", A::Unknown, "486ea46224d1bb4fb680f34f7c9ad96a8f24ec88be73ea8e5a6c65260e9cb8a7"},
      Sum{"", A::Unknown, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
      Sum{"C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Unknown, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"}
    );

    Accept(
      "Windows PowerShell: ... | Get-FileHash | Out-File -Width 300 x",
      "\n"
      "Algorithm       Hash                                                                   Path                                                                                                                                                                                                                 \n"
      "---------       ----                                                                   ----                                                                                                                                                                                                                 \n"
      "SHA256          2CF24DBA5FB0A30E26E83B2AC5B9E29E1B161E5C1FA7425E73043362938B9824       C:\\hashes\\a.txt                                                                                                                                                                                                      \n"
      "SHA256          486EA46224D1BB4FB680F34F7C9AD96A8F24EC88BE73EA8E5A6C65260E9CB8A7       C:\\hashes\\b c.txt                                                                                                                                                                                                    \n"
      "SHA256          E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855       C:\\hashes\\a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso                                                                                                        \n"
      "SHA256          2CF24DBA5FB0A30E26E83B2AC5B9E29E1B161E5C1FA7425E73043362938B9824       C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin                                                                                                                                                                                         \n"
      "\n"
      "\n",
      Format::Table,
      Sum{"C:\\hashes\\a.txt", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"},
      Sum{"C:\\hashes\\b c.txt", A::Sha256, "486ea46224d1bb4fb680f34f7c9ad96a8f24ec88be73ea8e5a6c65260e9cb8a7"},
      Sum{"C:\\hashes\\a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso", A::Sha256, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
      Sum{"C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"}
    );

    Accept(
      "Windows PowerShell: ... | Get-FileHash -Algorithm MD5 | Format-Table -HideTableHeaders > x",
      "\n"
      "MD5             5D41402ABC4B2A76B9719D911017C592                                       C:\\hashes\\a.txt                 \n"
      "MD5             7D793037A0760186574B0282F2F435E7                                       C:\\hashes\\b c.txt               \n"
      "MD5             D41D8CD98F00B204E9800998ECF8427E                                       C:\\hashes\\a folder with quite...\n"
      "MD5             5D41402ABC4B2A76B9719D911017C592                                       C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin    \n"
      "\n"
      "\n",
      Format::Sums,
      Sum{"C:\\hashes\\a.txt", A::Md5, "5d41402abc4b2a76b9719d911017c592"},
      Sum{"C:\\hashes\\b c.txt", A::Md5, "7d793037a0760186574b0282f2f435e7"},
      Sum{"", A::Md5, "d41d8cd98f00b204e9800998ecf8427e"},
      Sum{"C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Md5, "5d41402abc4b2a76b9719d911017c592"}
    );

    Accept(
      "Windows PowerShell: ... | Get-FileHash | Format-Table -Wrap > x",
      "\n"
      "Algorithm       Hash                                                                   Path                            \n"
      "---------       ----                                                                   ----                            \n"
      "SHA256          2CF24DBA5FB0A30E26E83B2AC5B9E29E1B161E5C1FA7425E73043362938B9824       C:\\hashes\\a.txt                 \n"
      "SHA256          486EA46224D1BB4FB680F34F7C9AD96A8F24EC88BE73EA8E5A6C65260E9CB8A7       C:\\hashes\\b c.txt               \n"
      "SHA256          E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855       C:\\hashes\\a folder with quite a \n"
      "                                                                                       long name\\another folder with   \n"
      "                                                                                       quite a long name\\the file with \n"
      "                                                                                       a long name.iso                 \n"
      "SHA256          2CF24DBA5FB0A30E26E83B2AC5B9E29E1B161E5C1FA7425E73043362938B9824       C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin    \n"
      "\n"
      "\n",
      Format::Table,
      Sum{"C:\\hashes\\a.txt", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"},
      Sum{"C:\\hashes\\b c.txt", A::Sha256, "486ea46224d1bb4fb680f34f7c9ad96a8f24ec88be73ea8e5a6c65260e9cb8a7"},
      Sum{"", A::Sha256, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
      Sum{"C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"}
    );

    Accept(
      "Windows PowerShell: ... | Get-FileHash -Algorithm SHA512 | Format-Table -Wrap > x",
      "\n"
      "Algorithm       Hash                                                                   Path                            \n"
      "---------       ----                                                                   ----                            \n"
      "SHA512          9B71D224BD62F3785D96D46AD3EA3D73319BFBC2890CAADAE2DFF72519673CA72323C3 C:\\hashes\\a.txt                 \n"
      "                D99BA5C11D7C7ACC6E14B8C5DA0C4663475C2E5C3ADEF46F73BCDEC043                                             \n"
      "SHA512          11853DF40F4B2B919D3815F64792E58D08663767A494BCBB38C0B2389D9140BBB17028 C:\\hashes\\b c.txt               \n"
      "                1B4A847BE7757BDE12C9CD0054CE3652D0AD3A1A0C92BABB69798246EE                                             \n"
      "SHA512          CF83E1357EEFB8BDF1542850D66D8007D620E4050B5715DC83F4A921D36CE9CE47D0D1 C:\\hashes\\a folder with quite a \n"
      "                3C5D85F2B0FF8318D2877EEC2F63B931BD47417A81A538327AF927DA3E             long name\\another folder with   \n"
      "                                                                                       quite a long name\\the file with \n"
      "                                                                                       a long name.iso                 \n"
      "SHA512          9B71D224BD62F3785D96D46AD3EA3D73319BFBC2890CAADAE2DFF72519673CA72323C3 C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin    \n"
      "                D99BA5C11D7C7ACC6E14B8C5DA0C4663475C2E5C3ADEF46F73BCDEC043                                             \n"
      "\n"
      "\n",
      Format::Table,
      Sum{"C:\\hashes\\a.txt", A::Sha512, "9b71d224bd62f3785d96d46ad3ea3d73319bfbc2890caadae2dff72519673ca72323c3d99ba5c11d7c7acc6e14b8c5da0c4663475c2e5c3adef46f73bcdec043"},
      Sum{"C:\\hashes\\b c.txt", A::Sha512, "11853df40f4b2b919d3815f64792e58d08663767a494bcbb38c0b2389d9140bbb170281b4a847be7757bde12c9cd0054ce3652d0ad3a1a0c92babb69798246ee"},
      Sum{"", A::Sha512, "cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e"},
      Sum{"C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Sha512, "9b71d224bd62f3785d96d46ad3ea3d73319bfbc2890caadae2dff72519673ca72323c3d99ba5c11d7c7acc6e14b8c5da0c4663475c2e5c3adef46f73bcdec043"}
    );

    Reject(
      "Windows PowerShell: ... | Get-FileHash | Select-Object Path, Hash | Format-Table -Wrap > x",
      "\n"
      "Path                                                                                                          Hash     \n"
      "----                                                                                                          ----     \n"
      "C:\\hashes\\a.txt                                                                                               2CF24DBA5\n"
      "                                                                                                              FB0A30E26\n"
      "                                                                                                              E83B2AC5B\n"
      "                                                                                                              9E29E1B16\n"
      "                                                                                                              1E5C1FA74\n"
      "                                                                                                              25E730433\n"
      "                                                                                                              62938B982\n"
      "                                                                                                              4        \n"
      "C:\\hashes\\b c.txt                                                                                             486EA4622\n"
      "                                                                                                              4D1BB4FB6\n"
      "                                                                                                              80F34F7C9\n"
      "                                                                                                              AD96A8F24\n"
      "                                                                                                              EC88BE73E\n"
      "                                                                                                              A8E5A6C65\n"
      "                                                                                                              260E9CB8A\n"
      "                                                                                                              7        \n"
      "C:\\hashes\\a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso E3B0C4429\n"
      "                                                                                                              8FC1C149A\n"
      "                                                                                                              FBF4C8996\n"
      "                                                                                                              FB92427AE\n"
      "                                                                                                              41E4649B9\n"
      "                                                                                                              34CA49599\n"
      "                                                                                                              1B7852B85\n"
      "                                                                                                              5        \n"
      "C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin                                                                                  2CF24DBA5\n"
      "                                                                                                              FB0A30E26\n"
      "                                                                                                              E83B2AC5B\n"
      "                                                                                                              9E29E1B16\n"
      "                                                                                                              1E5C1FA74\n"
      "                                                                                                              25E730433\n"
      "                                                                                                              62938B982\n"
      "                                                                                                              4        \n"
      "\n"
      "\n"
    );

    Accept(
      "PowerShell 7: ... | Get-FileHash -Algorithm SHA512 | Format-Table -Wrap > x",
      "\n"
      "Algorithm       Hash                                                                   Path\n"
      "---------       ----                                                                   ----\n"
      "SHA512          9B71D224BD62F3785D96D46AD3EA3D73319BFBC2890CAADAE2DFF72519673CA72323C3 C:\\hashes\\a.txt\n"
      "                D99BA5C11D7C7ACC6E14B8C5DA0C4663475C2E5C3ADEF46F73BCDEC043\n"
      "SHA512          11853DF40F4B2B919D3815F64792E58D08663767A494BCBB38C0B2389D9140BBB17028 C:\\hashes\\b c.txt\n"
      "                1B4A847BE7757BDE12C9CD0054CE3652D0AD3A1A0C92BABB69798246EE\n"
      "SHA512          CF83E1357EEFB8BDF1542850D66D8007D620E4050B5715DC83F4A921D36CE9CE47D0D1 C:\\hashes\\a folder with quite a\n"
      "                3C5D85F2B0FF8318D2877EEC2F63B931BD47417A81A538327AF927DA3E             long name\\another folder with\n"
      "                                                                                       quite a long name\\the file with\n"
      "                                                                                       a long name.iso\n"
      "SHA512          9B71D224BD62F3785D96D46AD3EA3D73319BFBC2890CAADAE2DFF72519673CA72323C3 C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin\n"
      "                D99BA5C11D7C7ACC6E14B8C5DA0C4663475C2E5C3ADEF46F73BCDEC043\n"
      "\n",
      Format::Table,
      Sum{"C:\\hashes\\a.txt", A::Sha512, "9b71d224bd62f3785d96d46ad3ea3d73319bfbc2890caadae2dff72519673ca72323c3d99ba5c11d7c7acc6e14b8c5da0c4663475c2e5c3adef46f73bcdec043"},
      Sum{"C:\\hashes\\b c.txt", A::Sha512, "11853df40f4b2b919d3815f64792e58d08663767a494bcbb38c0b2389d9140bbb170281b4a847be7757bde12c9cd0054ce3652d0ad3a1a0c92babb69798246ee"},
      Sum{"", A::Sha512, "cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e"},
      Sum{"C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Sha512, "9b71d224bd62f3785d96d46ad3ea3d73319bfbc2890caadae2dff72519673ca72323c3d99ba5c11d7c7acc6e14b8c5da0c4663475c2e5c3adef46f73bcdec043"}
    );

    Accept(
      "Windows PowerShell: ... | Get-FileHash | Format-List > x",
      "\n"
      "\n"
      "Algorithm : SHA256\n"
      "Hash      : 2CF24DBA5FB0A30E26E83B2AC5B9E29E1B161E5C1FA7425E73043362938B9824\n"
      "Path      : C:\\hashes\\a.txt\n"
      "\n"
      "Algorithm : SHA256\n"
      "Hash      : 486EA46224D1BB4FB680F34F7C9AD96A8F24EC88BE73EA8E5A6C65260E9CB8A7\n"
      "Path      : C:\\hashes\\b c.txt\n"
      "\n"
      "Algorithm : SHA256\n"
      "Hash      : E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855\n"
      "Path      : C:\\hashes\\a folder with quite a long name\\another folder with quite a long name\\the file with a long \n"
      "            name.iso\n"
      "\n"
      "Algorithm : SHA256\n"
      "Hash      : 2CF24DBA5FB0A30E26E83B2AC5B9E29E1B161E5C1FA7425E73043362938B9824\n"
      "Path      : C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin\n"
      "\n"
      "\n"
      "\n",
      Format::Properties,
      Sum{"C:\\hashes\\a.txt", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"},
      Sum{"C:\\hashes\\b c.txt", A::Sha256, "486ea46224d1bb4fb680f34f7c9ad96a8f24ec88be73ea8e5a6c65260e9cb8a7"},
      Sum{"C:\\hashes\\a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso", A::Sha256, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
      Sum{"C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"}
    );

    Accept(
      "Windows PowerShell: ... | Get-FileHash -Algorithm SHA512 | Format-List | Out-File -Width 60 x",
      "\n"
      "\n"
      "Algorithm : SHA512\n"
      "Hash      : 9B71D224BD62F3785D96D46AD3EA3D73319BFBC2890CAADA\n"
      "            E2DFF72519673CA72323C3D99BA5C11D7C7ACC6E14B8C5DA\n"
      "            0C4663475C2E5C3ADEF46F73BCDEC043\n"
      "Path      : C:\\hashes\\a.txt\n"
      "\n"
      "Algorithm : SHA512\n"
      "Hash      : 11853DF40F4B2B919D3815F64792E58D08663767A494BCBB\n"
      "            38C0B2389D9140BBB170281B4A847BE7757BDE12C9CD0054\n"
      "            CE3652D0AD3A1A0C92BABB69798246EE\n"
      "Path      : C:\\hashes\\b c.txt\n"
      "\n"
      "Algorithm : SHA512\n"
      "Hash      : CF83E1357EEFB8BDF1542850D66D8007D620E4050B5715DC\n"
      "            83F4A921D36CE9CE47D0D13C5D85F2B0FF8318D2877EEC2F\n"
      "            63B931BD47417A81A538327AF927DA3E\n"
      "Path      : C:\\hashes\\a folder with quite a long \n"
      "            name\\another folder with quite a long name\\the \n"
      "            file with a long name.iso\n"
      "\n"
      "Algorithm : SHA512\n"
      "Hash      : 9B71D224BD62F3785D96D46AD3EA3D73319BFBC2890CAADA\n"
      "            E2DFF72519673CA72323C3D99BA5C11D7C7ACC6E14B8C5DA\n"
      "            0C4663475C2E5C3ADEF46F73BCDEC043\n"
      "Path      : C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin\n"
      "\n"
      "\n"
      "\n",
      Format::Properties,
      Sum{"C:\\hashes\\a.txt", A::Sha512, "9b71d224bd62f3785d96d46ad3ea3d73319bfbc2890caadae2dff72519673ca72323c3d99ba5c11d7c7acc6e14b8c5da0c4663475c2e5c3adef46f73bcdec043"},
      Sum{"C:\\hashes\\b c.txt", A::Sha512, "11853df40f4b2b919d3815f64792e58d08663767a494bcbb38c0b2389d9140bbb170281b4a847be7757bde12c9cd0054ce3652d0ad3a1a0c92babb69798246ee"},
      Sum{"C:\\hashes\\a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso", A::Sha512, "cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e"},
      Sum{"C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Sha512, "9b71d224bd62f3785d96d46ad3ea3d73319bfbc2890caadae2dff72519673ca72323c3d99ba5c11d7c7acc6e14b8c5da0c4663475c2e5c3adef46f73bcdec043"}
    );

    Accept(
      "Windows PowerShell: ... | Get-FileHash -Algorithm SHA1 | Export-Csv x",
      "#TYPE Microsoft.Powershell.Utility.FileHash\n"
      "\"Algorithm\",\"Hash\",\"Path\"\n"
      "\"SHA1\",\"AAF4C61DDCC5E8A2DABEDE0F3B482CD9AEA9434D\",\"C:\\hashes\\a.txt\"\n"
      "\"SHA1\",\"7C211433F02071597741E6FF5A8EA34789ABBF43\",\"C:\\hashes\\b c.txt\"\n"
      "\"SHA1\",\"DA39A3EE5E6B4B0D3255BFEF95601890AFD80709\",\"C:\\hashes\\a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso\"\n"
      "\"SHA1\",\"AAF4C61DDCC5E8A2DABEDE0F3B482CD9AEA9434D\",\"C:\\hashes\\dir\\na?ve ?\?\?\?.bin\"\n",
      Format::Delimited,
      Sum{"C:\\hashes\\a.txt", A::Sha1, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"},
      Sum{"C:\\hashes\\b c.txt", A::Sha1, "7c211433f02071597741e6ff5a8ea34789abbf43"},
      Sum{"C:\\hashes\\a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso", A::Sha1, "da39a3ee5e6b4b0d3255bfef95601890afd80709"},
      Sum{"C:\\hashes\\dir\\na?ve ?\?\?\?.bin", A::Sha1, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"}
    );

    Accept(
      "Windows PowerShell: ... | Get-FileHash -Algorithm MD5 | ConvertTo-Csv -Delimiter \"`t\" > x",
      "#TYPE Microsoft.Powershell.Utility.FileHash\n"
      "\"Algorithm\"\t\"Hash\"\t\"Path\"\n"
      "\"MD5\"\t\"5D41402ABC4B2A76B9719D911017C592\"\t\"C:\\hashes\\a.txt\"\n"
      "\"MD5\"\t\"7D793037A0760186574B0282F2F435E7\"\t\"C:\\hashes\\b c.txt\"\n",
      Format::Delimited,
      Sum{"C:\\hashes\\a.txt", A::Md5, "5d41402abc4b2a76b9719d911017c592"},
      Sum{"C:\\hashes\\b c.txt", A::Md5, "7d793037a0760186574b0282f2f435e7"}
    );

    Accept(
      "PowerShell 7: Get-ChildItem -Recurse -File | Get-FileHash > x",
      "\n"
      "Algorithm       Hash                                                                   Path\n"
      "---------       ----                                                                   ----\n"
      "SHA256          2CF24DBA5FB0A30E26E83B2AC5B9E29E1B161E5C1FA7425E73043362938B9824       C:\\hashes\\a.txt\n"
      "SHA256          486EA46224D1BB4FB680F34F7C9AD96A8F24EC88BE73EA8E5A6C65260E9CB8A7       C:\\hashes\\b c.txt\n"
      "SHA256          E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855       C:\\hashes\\a folder with quite a \342\200\246\n"
      "SHA256          2CF24DBA5FB0A30E26E83B2AC5B9E29E1B161E5C1FA7425E73043362938B9824       C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin\n"
      "\n",
      Format::Table,
      Sum{"C:\\hashes\\a.txt", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"},
      Sum{"C:\\hashes\\b c.txt", A::Sha256, "486ea46224d1bb4fb680f34f7c9ad96a8f24ec88be73ea8e5a6c65260e9cb8a7"},
      Sum{"", A::Sha256, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
      Sum{"C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"}
    );

    Reject(
      "PowerShell 7: Get-ChildItem -Recurse -File | Get-FileHash -Algorithm SHA512 > x",
      "\n"
      "Algorithm       Hash                                                                   Path\n"
      "---------       ----                                                                   ----\n"
      "SHA512          9B71D224BD62F3785D96D46AD3EA3D73319BFBC2890CAADAE2DFF72519673CA72323C\342\200\246 C:\\hashes\\a.txt\n"
      "SHA512          11853DF40F4B2B919D3815F64792E58D08663767A494BCBB38C0B2389D9140BBB1702\342\200\246 C:\\hashes\\b c.txt\n"
      "SHA512          CF83E1357EEFB8BDF1542850D66D8007D620E4050B5715DC83F4A921D36CE9CE47D0D\342\200\246 C:\\hashes\\a folder with quite a \342\200\246\n"
      "SHA512          9B71D224BD62F3785D96D46AD3EA3D73319BFBC2890CAADAE2DFF72519673CA72323C\342\200\246 C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin\n"
      "\n"
    );

    Accept(
      "PowerShell 7: ... | Get-FileHash -Algorithm SHA512 | Format-List > x",
      "\n"
      "Algorithm : SHA512\n"
      "Hash      : 9B71D224BD62F3785D96D46AD3EA3D73319BFBC2890CAADAE2DFF72519673CA72323C3D99BA5C11D7C7ACC6E14B8C5DA0C4663475C2E5C3ADEF46F73BCDEC043\n"
      "Path      : C:\\hashes\\a.txt\n"
      "\n"
      "Algorithm : SHA512\n"
      "Hash      : 11853DF40F4B2B919D3815F64792E58D08663767A494BCBB38C0B2389D9140BBB170281B4A847BE7757BDE12C9CD0054CE3652D0AD3A1A0C92BABB69798246EE\n"
      "Path      : C:\\hashes\\b c.txt\n"
      "\n"
      "Algorithm : SHA512\n"
      "Hash      : CF83E1357EEFB8BDF1542850D66D8007D620E4050B5715DC83F4A921D36CE9CE47D0D13C5D85F2B0FF8318D2877EEC2F63B931BD47417A81A538327AF927DA3E\n"
      "Path      : C:\\hashes\\a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso\n"
      "\n"
      "Algorithm : SHA512\n"
      "Hash      : 9B71D224BD62F3785D96D46AD3EA3D73319BFBC2890CAADAE2DFF72519673CA72323C3D99BA5C11D7C7ACC6E14B8C5DA0C4663475C2E5C3ADEF46F73BCDEC043\n"
      "Path      : C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin\n"
      "\n",
      Format::Properties,
      Sum{"C:\\hashes\\a.txt", A::Sha512, "9b71d224bd62f3785d96d46ad3ea3d73319bfbc2890caadae2dff72519673ca72323c3d99ba5c11d7c7acc6e14b8c5da0c4663475c2e5c3adef46f73bcdec043"},
      Sum{"C:\\hashes\\b c.txt", A::Sha512, "11853df40f4b2b919d3815f64792e58d08663767a494bcbb38c0b2389d9140bbb170281b4a847be7757bde12c9cd0054ce3652d0ad3a1a0c92babb69798246ee"},
      Sum{"C:\\hashes\\a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso", A::Sha512, "cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e"},
      Sum{"C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Sha512, "9b71d224bd62f3785d96d46ad3ea3d73319bfbc2890caadae2dff72519673ca72323c3d99ba5c11d7c7acc6e14b8c5da0c4663475c2e5c3adef46f73bcdec043"}
    );

    Accept(
      "PowerShell 7: ... | Get-FileHash -Algorithm SHA1 | Export-Csv x",
      "\"Algorithm\",\"Hash\",\"Path\"\n"
      "\"SHA1\",\"AAF4C61DDCC5E8A2DABEDE0F3B482CD9AEA9434D\",\"C:\\hashes\\a.txt\"\n"
      "\"SHA1\",\"7C211433F02071597741E6FF5A8EA34789ABBF43\",\"C:\\hashes\\b c.txt\"\n"
      "\"SHA1\",\"DA39A3EE5E6B4B0D3255BFEF95601890AFD80709\",\"C:\\hashes\\a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso\"\n"
      "\"SHA1\",\"AAF4C61DDCC5E8A2DABEDE0F3B482CD9AEA9434D\",\"C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin\"\n",
      Format::Delimited,
      Sum{"C:\\hashes\\a.txt", A::Sha1, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"},
      Sum{"C:\\hashes\\b c.txt", A::Sha1, "7c211433f02071597741e6ff5a8ea34789abbf43"},
      Sum{"C:\\hashes\\a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso", A::Sha1, "da39a3ee5e6b4b0d3255bfef95601890afd80709"},
      Sum{"C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Sha1, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"}
    );
  }

  void TestCertUtil() {
    Accept(
      "certutil -hashfile a.txt",
      "SHA1 hash of a.txt:\n"
      "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d\n"
      "CertUtil: -hashfile command completed successfully.\n",
      Format::CertUtil,
      Sum{"a.txt", A::Sha1, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"}
    );

    Accept(
      "certutil -hashfile a.txt SHA384",
      "SHA384 hash of a.txt:\n"
      "59e1748777448c69de6b800d7a33bbfb9ff1b463e44354c3553bcdb9c666fa90125a3c79f90397bdf5f6a13de828684f\n"
      "CertUtil: -hashfile command completed successfully.\n",
      Format::CertUtil,
      Sum{"a.txt", A::Sha384, "59e1748777448c69de6b800d7a33bbfb9ff1b463e44354c3553bcdb9c666fa90125a3c79f90397bdf5f6a13de828684f"}
    );

    Accept(
      "certutil -hashfile \"C:\\hashes\\b c.txt\" SHA512",
      "SHA512 hash of C:\\hashes\\b c.txt:\n"
      "11853df40f4b2b919d3815f64792e58d08663767a494bcbb38c0b2389d9140bbb170281b4a847be7757bde12c9cd0054ce3652d0ad3a1a0c92babb69798246ee\n"
      "CertUtil: -hashfile command completed successfully.\n",
      Format::CertUtil,
      Sum{"C:\\hashes\\b c.txt", A::Sha512, "11853df40f4b2b919d3815f64792e58d08663767a494bcbb38c0b2389d9140bbb170281b4a847be7757bde12c9cd0054ce3652d0ad3a1a0c92babb69798246ee"}
    );

    Accept(
      "for %f in (*.txt missing.bin) do certutil -hashfile \"%f\" SHA1",
      "SHA1 hash of a.txt:\n"
      "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d\n"
      "CertUtil: -hashfile command completed successfully.\n"
      "SHA1 hash of b c.txt:\n"
      "7c211433f02071597741e6ff5a8ea34789abbf43\n"
      "CertUtil: -hashfile command completed successfully.\n"
      "CertUtil: -hashfile command FAILED: 0x80070002 (WIN32: 2 ERROR_FILE_NOT_FOUND)\n"
      "CertUtil: The system cannot find the file specified.\n",
      Format::CertUtil,
      Sum{"a.txt", A::Sha1, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"},
      Sum{"b c.txt", A::Sha1, "7c211433f02071597741e6ff5a8ea34789abbf43"}
    );

    Reject(
      "certutil -hashfile missing.txt MD5",
      "CertUtil: -hashfile command FAILED: 0x80070002 (WIN32: 2 ERROR_FILE_NOT_FOUND)\n"
      "CertUtil: The system cannot find the file specified.\n"
    );
  }

  void TestSevenZip() {
    AcceptBytes(
      "7z h a.txt \"b c.txt\" dir",
      "\r\n"
      "7-Zip 26.06 (x64) : Copyright (c) 1999-2026 Igor Pavlov : 2026-11-06\r\n"
      "\r\n"
      "Scanning\r\n"
      "1 folder, 3 files, 15 bytes (1 KiB)\r\n"
      "\r\n"
      "CRC32             Size  Name\r\n"
      "-------- -------------  ------------\r\n"
      "3610A686             5  a.txt\r\n"
      "3A771143             5  b c.txt\r\n"
      "                        dir\\\r\n"
      "3610A686             5  dir\\na\213ve ____.bin\r\n"
      "-------- -------------  ------------\r\n"
      "A6985E4F-00000000            15  \r\n"
      "\r\n"
      "Folders: 1\r\n"
      "Files: 3\r\n"
      "Size: 15\r\n"
      "\r\n"
      "CRC32  for data:              A6985E4F-00000000\r\n"
      "CRC32  for data and names:    18B816C3-00000002\r\n"
      "\r\n"
      "Everything is Ok\r\n",
      Format::Table,
      Sum{"a.txt", A::Crc32, "3610a686"},
      Sum{"b c.txt", A::Crc32, "3a771143"},
      Sum{"dir\\na\213ve ____.bin", A::Crc32, "3610a686"}
    );

    AcceptBytes(
      "7z h -scrcSHA256 *",
      "\r\n"
      "7-Zip 26.06 (x64) : Copyright (c) 1999-2026 Igor Pavlov : 2026-11-06\r\n"
      "\r\n"
      "Scanning\r\n"
      "3 folders, 4 files, 15 bytes (1 KiB)\r\n"
      "\r\n"
      "SHA256                                                                    Size  Name\r\n"
      "---------------------------------------------------------------- -------------  ------------\r\n"
      "                                                                                a folder with quite a long name\\\r\n"
      "                                                                                a folder with quite a long name\\another folder with quite a long name\\\r\n"
      "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855             0  a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso\r\n"
      "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824             5  a.txt\r\n"
      "486ea46224d1bb4fb680f34f7c9ad96a8f24ec88be73ea8e5a6c65260e9cb8a7             5  b c.txt\r\n"
      "                                                                                dir\\\r\n"
      "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824             5  dir\\na\213ve ____.bin\r\n"
      "---------------------------------------------------------------- -------------  ------------\r\n"
      "8303051a7c2e20819c4c606da07d58cdedfe6925625d0398e50a6506ad05a246-00000001            15  \r\n"
      "\r\n"
      "Folders: 3\r\n"
      "Files: 4\r\n"
      "Size: 15\r\n"
      "\r\n"
      "SHA256 for data:              8303051a7c2e20819c4c606da07d58cdedfe6925625d0398e50a6506ad05a246-00000001\r\n"
      "SHA256 for data and names:    57ca8309eacdac256770279a0ffa19cb988f327cdcef1c40785945550fd719eb-00000002\r\n"
      "\r\n"
      "Everything is Ok\r\n",
      Format::Table,
      Sum{"a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso", A::Sha256, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
      Sum{"a.txt", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"},
      Sum{"b c.txt", A::Sha256, "486ea46224d1bb4fb680f34f7c9ad96a8f24ec88be73ea8e5a6c65260e9cb8a7"},
      Sum{"dir\\na\213ve ____.bin", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"}
    );

    AcceptBytes(
      "7z h -scrcSHA1 -scrcCRC64 -r *",
      "\r\n"
      "7-Zip 26.06 (x64) : Copyright (c) 1999-2026 Igor Pavlov : 2026-11-06\r\n"
      "\r\n"
      "Scanning\r\n"
      "3 folders, 4 files, 15 bytes (1 KiB)\r\n"
      "\r\n"
      "CRC64            SHA1                                              Size  Name\r\n"
      "---------------- ---------------------------------------- -------------  ------------\r\n"
      "                                                                         a folder with quite a long name\\\r\n"
      "                                                                         a folder with quite a long name\\another folder with quite a long name\\\r\n"
      "0000000000000000 da39a3ee5e6b4b0d3255bfef95601890afd80709             0  a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso\r\n"
      "9B1EDAE5DBB937B1 aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d             5  a.txt\r\n"
      "3E10FCFA54E158F8 7c211433f02071597741e6ff5a8ea34789abbf43             5  b c.txt\r\n"
      "                                                                         dir\\\r\n"
      "9B1EDAE5DBB937B1 aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d             5  dir\\na\213ve ____.bin\r\n"
      "---------------- ---------------------------------------- -------------  ------------\r\n"
      "744EB2C60C53C85A-00000001 aa44455d07188eac5e14630f677f148a96d74ee7-00000000            15  \r\n"
      "\r\n"
      "Folders: 3\r\n"
      "Files: 4\r\n"
      "Size: 15\r\n"
      "\r\n"
      "CRC64  for data:              744EB2C60C53C85A-00000001\r\n"
      "CRC64  for data and names:    90148D7122211EB6-00000003\r\n"
      "\r\n"
      "SHA1   for data:              aa44455d07188eac5e14630f677f148a96d74ee7-00000000\r\n"
      "SHA1   for data and names:    3e58da5242089a14ed48f3ba58db13445bc4d004-00000003\r\n"
      "\r\n"
      "Everything is Ok\r\n",
      Format::Table,
      Sum{"a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso", A::Crc64, "0000000000000000"},
      Sum{"a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso", A::Sha1, "da39a3ee5e6b4b0d3255bfef95601890afd80709"},
      Sum{"a.txt", A::Crc64, "9b1edae5dbb937b1"},
      Sum{"a.txt", A::Sha1, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"},
      Sum{"b c.txt", A::Crc64, "3e10fcfa54e158f8"},
      Sum{"b c.txt", A::Sha1, "7c211433f02071597741e6ff5a8ea34789abbf43"},
      Sum{"dir\\na\213ve ____.bin", A::Crc64, "9b1edae5dbb937b1"},
      Sum{"dir\\na\213ve ____.bin", A::Sha1, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"}
    );

    Accept(
      "7z h -scrc* a.txt",
      "\n"
      "7-Zip 26.06 (x64) : Copyright (c) 1999-2026 Igor Pavlov : 2026-11-06\n"
      "\n"
      "Scanning\n"
      "1 file, 5 bytes (1 KiB)\n"
      "\n"
      "CRC32    CRC64            SHA256                                                           SHA1                                     BLAKE2sp                                                         MD5                              XXH64            SHA384                                                                                           SHA512                                                                                                                           SHA3-256                                                                  Size  Name\n"
      "-------- ---------------- ---------------------------------------------------------------- ---------------------------------------- ---------------------------------------------------------------- -------------------------------- ---------------- ------------------------------------------------------------------------------------------------ -------------------------------------------------------------------------------------------------------------------------------- ---------------------------------------------------------------- -------------  ------------\n"
      "3610A686 9B1EDAE5DBB937B1 2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824 aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d 223dfe42565ddf97210b34a384860b603717d5c63c1872c9fc99f1b15de6631b 5d41402abc4b2a76b9719d911017c592 26C7827D889F6DA3 59e1748777448c69de6b800d7a33bbfb9ff1b463e44354c3553bcdb9c666fa90125a3c79f90397bdf5f6a13de828684f 9b71d224bd62f3785d96d46ad3ea3d73319bfbc2890caadae2dff72519673ca72323c3d99ba5c11d7c7acc6e14b8c5da0c4663475c2e5c3adef46f73bcdec043 3338be694f50c5f338814986cdf0686453a888b84f424d792af4b9202398f392             5  a.txt\n"
      "-------- ---------------- ---------------------------------------------------------------- ---------------------------------------- ---------------------------------------------------------------- -------------------------------- ---------------- ------------------------------------------------------------------------------------------------ -------------------------------------------------------------------------------------------------------------------------------- ---------------------------------------------------------------- -------------  ------------\n"
      "3610A686 9B1EDAE5DBB937B1 2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824 aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d 223dfe42565ddf97210b34a384860b603717d5c63c1872c9fc99f1b15de6631b 5d41402abc4b2a76b9719d911017c592 26C7827D889F6DA3 59e1748777448c69de6b800d7a33bbfb9ff1b463e44354c3553bcdb9c666fa90125a3c79f90397bdf5f6a13de828684f 9b71d224bd62f3785d96d46ad3ea3d73319bfbc2890caadae2dff72519673ca72323c3d99ba5c11d7c7acc6e14b8c5da0c4663475c2e5c3adef46f73bcdec043 3338be694f50c5f338814986cdf0686453a888b84f424d792af4b9202398f392             5  \n"
      "\n"
      "Size: 5\n"
      "\n"
      "CRC32  for data:              3610A686\n"
      "\n"
      "CRC64  for data:              9B1EDAE5DBB937B1\n"
      "\n"
      "SHA256 for data:              2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824\n"
      "\n"
      "SHA1   for data:              aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d\n"
      "\n"
      "BLAKE2sp for data:              223dfe42565ddf97210b34a384860b603717d5c63c1872c9fc99f1b15de6631b\n"
      "\n"
      "MD5    for data:              5d41402abc4b2a76b9719d911017c592\n"
      "\n"
      "XXH64  for data:              26C7827D889F6DA3\n"
      "\n"
      "SHA384 for data:              59e1748777448c69de6b800d7a33bbfb9ff1b463e44354c3553bcdb9c666fa90125a3c79f90397bdf5f6a13de828684f\n"
      "\n"
      "SHA512 for data:              9b71d224bd62f3785d96d46ad3ea3d73319bfbc2890caadae2dff72519673ca72323c3d99ba5c11d7c7acc6e14b8c5da0c4663475c2e5c3adef46f73bcdec043\n"
      "\n"
      "SHA3-256 for data:              3338be694f50c5f338814986cdf0686453a888b84f424d792af4b9202398f392\n"
      "\n"
      "Everything is Ok\n",
      Format::Table,
      Sum{"a.txt", A::Crc32, "3610a686"},
      Sum{"a.txt", A::Crc64, "9b1edae5dbb937b1"},
      Sum{"a.txt", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"},
      Sum{"a.txt", A::Sha1, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"},
      Sum{"a.txt", A::Blake2sp, "223dfe42565ddf97210b34a384860b603717d5c63c1872c9fc99f1b15de6631b"},
      Sum{"a.txt", A::Md5, "5d41402abc4b2a76b9719d911017c592"},
      Sum{"a.txt", A::Xxh64, "26c7827d889f6da3"},
      Sum{"a.txt", A::Sha384, "59e1748777448c69de6b800d7a33bbfb9ff1b463e44354c3553bcdb9c666fa90125a3c79f90397bdf5f6a13de828684f"},
      Sum{"a.txt", A::Sha512, "9b71d224bd62f3785d96d46ad3ea3d73319bfbc2890caadae2dff72519673ca72323c3d99ba5c11d7c7acc6e14b8c5da0c4663475c2e5c3adef46f73bcdec043"},
      Sum{"a.txt", A::Sha3_256, "3338be694f50c5f338814986cdf0686453a888b84f424d792af4b9202398f392"}
    );

    Accept(
      "7z h -sccUTF-8 -scrcSHA1 dir",
      "\n"
      "7-Zip 26.06 (x64) : Copyright (c) 1999-2026 Igor Pavlov : 2026-11-06\n"
      "\n"
      "Scanning\n"
      "1 folder, 1 file, 5 bytes (1 KiB)\n"
      "\n"
      "SHA1                                              Size  Name\n"
      "---------------------------------------- -------------  ------------\n"
      "                                                        dir\\\n"
      "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d             5  dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin\n"
      "---------------------------------------- -------------  ------------\n"
      "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d             5  \n"
      "\n"
      "Folders: 1\n"
      "Files: 1\n"
      "Size: 5\n"
      "\n"
      "SHA1   for data:              aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d\n"
      "SHA1   for data and names:    3af13581898661e307a63c73482f3043d5e8c2d9-00000000\n"
      "\n"
      "Everything is Ok\n",
      Format::Table,
      Sum{"dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Sha1, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"}
    );

    Accept(
      "7z a -thash -scrcSHA256 x.sha256 *",
      "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855  a folder with quite a long name/another folder with quite a long name/the file with a long name.iso\n"
      "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824  a.txt\n"
      "486ea46224d1bb4fb680f34f7c9ad96a8f24ec88be73ea8e5a6c65260e9cb8a7  b c.txt\n"
      "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824  dir/na\303\257ve \321\204\320\260\320\271\320\273.bin\n",
      Format::Sums,
      Sum{"a folder with quite a long name/another folder with quite a long name/the file with a long name.iso", A::Unknown, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
      Sum{"a.txt", A::Unknown, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"},
      Sum{"b c.txt", A::Unknown, "486ea46224d1bb4fb680f34f7c9ad96a8f24ec88be73ea8e5a6c65260e9cb8a7"},
      Sum{"dir/na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Unknown, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"}
    );
  }

  void TestCoreutils() {
    Accept(
      "md5sum a.txt \"b c.txt\" \"dir/na\303\257ve \321\204\320\260\320\271\320\273.bin\"",
      "5d41402abc4b2a76b9719d911017c592 *a.txt\n"
      "7d793037a0760186574b0282f2f435e7 *b c.txt\n"
      "5d41402abc4b2a76b9719d911017c592 *dir/na\303\257ve \321\204\320\260\320\271\320\273.bin\n",
      Format::Sums,
      Sum{"a.txt", A::Unknown, "5d41402abc4b2a76b9719d911017c592"},
      Sum{"b c.txt", A::Unknown, "7d793037a0760186574b0282f2f435e7"},
      Sum{"dir/na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Unknown, "5d41402abc4b2a76b9719d911017c592"}
    );

    Accept(
      "sha1sum 'dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin' a.txt",
      "\\aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d *dir\\\\na\303\257ve \321\204\320\260\320\271\320\273.bin\n"
      "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d *a.txt\n",
      Format::Sums,
      Sum{"dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Unknown, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"},
      Sum{"a.txt", A::Unknown, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"}
    );

    Accept(
      "sha1sum --tag 'dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin'",
      "\\SHA1 (dir\\\\na\303\257ve \321\204\320\260\320\271\320\273.bin) = aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d\n",
      Format::Sums,
      Sum{"dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Sha1, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"}
    );

    Accept(
      "sha512sum --tag a.txt \"b c.txt\" \"dir/na\303\257ve \321\204\320\260\320\271\320\273.bin\"",
      "SHA512 (a.txt) = 9b71d224bd62f3785d96d46ad3ea3d73319bfbc2890caadae2dff72519673ca72323c3d99ba5c11d7c7acc6e14b8c5da0c4663475c2e5c3adef46f73bcdec043\n"
      "SHA512 (b c.txt) = 11853df40f4b2b919d3815f64792e58d08663767a494bcbb38c0b2389d9140bbb170281b4a847be7757bde12c9cd0054ce3652d0ad3a1a0c92babb69798246ee\n"
      "SHA512 (dir/na\303\257ve \321\204\320\260\320\271\320\273.bin) = 9b71d224bd62f3785d96d46ad3ea3d73319bfbc2890caadae2dff72519673ca72323c3d99ba5c11d7c7acc6e14b8c5da0c4663475c2e5c3adef46f73bcdec043\n",
      Format::Sums,
      Sum{"a.txt", A::Sha512, "9b71d224bd62f3785d96d46ad3ea3d73319bfbc2890caadae2dff72519673ca72323c3d99ba5c11d7c7acc6e14b8c5da0c4663475c2e5c3adef46f73bcdec043"},
      Sum{"b c.txt", A::Sha512, "11853df40f4b2b919d3815f64792e58d08663767a494bcbb38c0b2389d9140bbb170281b4a847be7757bde12c9cd0054ce3652d0ad3a1a0c92babb69798246ee"},
      Sum{"dir/na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Sha512, "9b71d224bd62f3785d96d46ad3ea3d73319bfbc2890caadae2dff72519673ca72323c3d99ba5c11d7c7acc6e14b8c5da0c4663475c2e5c3adef46f73bcdec043"}
    );

    Accept(
      "b2sum -l 256 --tag a.txt \"b c.txt\"",
      "BLAKE2b-256 (a.txt) = 324dcf027dd4a30a932c441f365a25e86b173defa4b8e58948253471b81b72cf\n"
      "BLAKE2b-256 (b c.txt) = 9a3440c9d1529b122faceef33739b6e814616658d53faaf6e4f129fb20edfb13\n",
      Format::Sums,
      Sum{"a.txt", A::Blake2b, "324dcf027dd4a30a932c441f365a25e86b173defa4b8e58948253471b81b72cf"},
      Sum{"b c.txt", A::Blake2b, "9a3440c9d1529b122faceef33739b6e814616658d53faaf6e4f129fb20edfb13"}
    );

    Accept(
      "sha256sum < a.txt",
      "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824 *-\n",
      Format::Sums,
      Sum{"", A::Unknown, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"}
    );

    Reject(
      "cksum a.txt \"b c.txt\"",
      "3287646509 5 a.txt\n"
      "141363034 5 b c.txt\n"
    );
  }

  void TestOpenSsl() {
    Accept(
      "openssl dgst -md5 a.txt \"b c.txt\"",
      "MD5(a.txt)= 5d41402abc4b2a76b9719d911017c592\n"
      "MD5(b c.txt)= 7d793037a0760186574b0282f2f435e7\n",
      Format::Sums,
      Sum{"a.txt", A::Md5, "5d41402abc4b2a76b9719d911017c592"},
      Sum{"b c.txt", A::Md5, "7d793037a0760186574b0282f2f435e7"}
    );

    Accept(
      "openssl dgst -sha256 a.txt",
      "SHA2-256(a.txt)= 2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824\n",
      Format::Sums,
      Sum{"a.txt", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"}
    );

    Accept(
      "openssl dgst -sha256 -r a.txt \"b c.txt\"",
      "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824 *a.txt\n"
      "486ea46224d1bb4fb680f34f7c9ad96a8f24ec88be73ea8e5a6c65260e9cb8a7 *b c.txt\n",
      Format::Sums,
      Sum{"a.txt", A::Unknown, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"},
      Sum{"b c.txt", A::Unknown, "486ea46224d1bb4fb680f34f7c9ad96a8f24ec88be73ea8e5a6c65260e9cb8a7"}
    );

    Accept(
      "openssl dgst -sha1 -c a.txt",
      "SHA1(a.txt)= aa:f4:c6:1d:dc:c5:e8:a2:da:be:de:0f:3b:48:2c:d9:ae:a9:43:4d\n",
      Format::Sums,
      Sum{"a.txt", A::Sha1, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"}
    );

    Accept(
      "openssl dgst -sha3-256 a.txt",
      "SHA3-256(a.txt)= 3338be694f50c5f338814986cdf0686453a888b84f424d792af4b9202398f392\n",
      Format::Sums,
      Sum{"a.txt", A::Sha3_256, "3338be694f50c5f338814986cdf0686453a888b84f424d792af4b9202398f392"}
    );

    Accept(
      "openssl dgst -blake2b512 a.txt",
      "BLAKE2B-512(a.txt)= e4cfa39a3d37be31c59609e807970799caa68a19bfaa15135f165085e01d41a65ba1e1b146aeb6bd0092b49eac214c103ccfa3a365954bbbe52f74a2b3620c94\n",
      Format::Sums,
      Sum{"a.txt", A::Blake2b, "e4cfa39a3d37be31c59609e807970799caa68a19bfaa15135f165085e01d41a65ba1e1b146aeb6bd0092b49eac214c103ccfa3a365954bbbe52f74a2b3620c94"}
    );

    Accept(
      "openssl dgst -sha512-256 a.txt",
      "SHA2-512/256(a.txt)= e30d87cfa2a75db545eac4d61baf970366a8357c7f72fa95b52d0accb698f13a\n",
      Format::Sums,
      Sum{"a.txt", A::Sha512_256, "e30d87cfa2a75db545eac4d61baf970366a8357c7f72fa95b52d0accb698f13a"}
    );

    Accept(
      "openssl dgst -ripemd160 a.txt",
      "RIPEMD-160(a.txt)= 108f07b8382412612c048d07d13f814118445acd\n",
      Format::Sums,
      Sum{"a.txt", A::Ripemd160, "108f07b8382412612c048d07d13f814118445acd"}
    );

    Accept(
      "openssl dgst -sm3 a.txt",
      "SM3(a.txt)= becbbfaae6548b8bf0cfcad5a27183cd1be6093b1cceccc303d9c61d0a645268\n",
      Format::Sums,
      Sum{"a.txt", A::Sm3, "becbbfaae6548b8bf0cfcad5a27183cd1be6093b1cceccc303d9c61d0a645268"}
    );

    Accept(
      "openssl dgst -sha256 -binary a.txt | openssl base64",
      "LPJNul+wow4m6DsqxbninhsWHlwfp0JecwQzYpOLmCQ=\n",
      Format::Digests,
      Sum{"", A::Unknown, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"}
    );

    Accept(
      "openssl sha256 < a.txt",
      "SHA2-256(stdin)= 2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824\n",
      Format::Sums,
      Sum{"", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"}
    );
  }

  void TestGpg() {
    Accept(
      "gpg --print-md md5 a.txt \"b c.txt\"",
      "a.txt: 5D 41 40 2A BC 4B 2A 76  B9 71 9D 91 10 17 C5 92\n"
      "b c.txt: 7D 79 30 37 A0 76 01 86  57 4B 02 82 F2 F4 35 E7\n",
      Format::Listing,
      Sum{"a.txt", A::Unknown, "5d41402abc4b2a76b9719d911017c592"},
      Sum{"b c.txt", A::Unknown, "7d793037a0760186574b0282f2f435e7"}
    );

    Accept(
      "gpg --print-md sha1 a.txt",
      "a.txt: AAF4 C61D DCC5 E8A2 DABE  DE0F 3B48 2CD9 AEA9 434D\n",
      Format::Listing,
      Sum{"a.txt", A::Unknown, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"}
    );

    Accept(
      "gpg --print-md sha256 a.txt \"dir/na\303\257ve \321\204\320\260\320\271\320\273.bin\"",
      "a.txt: 2CF24DBA 5FB0A30E 26E83B2A C5B9E29E 1B161E5C 1FA7425E 73043362 938B9824\n"
      "dir/na\303\257ve \321\204\320\260\320\271\320\273.bin: 2CF24DBA 5FB0A30E 26E83B2A C5B9E29E 1B161E5C 1FA7425E\n"
      "                         73043362 938B9824\n",
      Format::Listing,
      Sum{"a.txt", A::Unknown, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"},
      Sum{"dir/na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Unknown, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"}
    );

    Accept(
      "gpg --print-md sha512 a.txt \"b c.txt\"",
      "a.txt: 9B71D224 BD62F378 5D96D46A D3EA3D73 319BFBC2 890CAADA E2DFF725 19673CA7\n"
      "       2323C3D9 9BA5C11D 7C7ACC6E 14B8C5DA 0C466347 5C2E5C3A DEF46F73 BCDEC043\n"
      "b c.txt: 11853DF4 0F4B2B91 9D3815F6 4792E58D 08663767 A494BCBB 38C0B238\n"
      "         9D9140BB B170281B 4A847BE7 757BDE12 C9CD0054 CE3652D0 AD3A1A0C\n"
      "         92BABB69 798246EE\n",
      Format::Listing,
      Sum{"a.txt", A::Unknown, "9b71d224bd62f3785d96d46ad3ea3d73319bfbc2890caadae2dff72519673ca72323c3d99ba5c11d7c7acc6e14b8c5da0c4663475c2e5c3adef46f73bcdec043"},
      Sum{"b c.txt", A::Unknown, "11853df40f4b2b919d3815f64792e58d08663767a494bcbb38c0b2389d9140bbb170281b4a847be7757bde12c9cd0054ce3652d0ad3a1a0c92babb69798246ee"}
    );

    Accept(
      "gpg --print-md sha512 \"a folder with quite a long name/.../the file with a long name.iso\"",
      "a folder with quite a long name/another folder with quite a long name/the file with a long name.iso: \n"
      "CF83E135 7EEFB8BD F1542850 D66D8007 D620E405 0B5715DC 83F4A921 D36CE9CE\n"
      "47D0D13C 5D85F2B0 FF8318D2 877EEC2F 63B931BD 47417A81 A538327A F927DA3E\n",
      Format::Listing,
      Sum{"a folder with quite a long name/another folder with quite a long name/the file with a long name.iso", A::Unknown, "cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e"}
    );

    Accept(
      "gpg --print-mds a.txt \"b c.txt\"",
      "a.txt:    MD5 = 5D 41 40 2A BC 4B 2A 76  B9 71 9D 91 10 17 C5 92\n"
      "a.txt:   SHA1 = AAF4 C61D DCC5 E8A2 DABE  DE0F 3B48 2CD9 AEA9 434D\n"
      "a.txt: RMD160 = 108F 07B8 3824 1261 2C04  8D07 D13F 8141 1844 5ACD\n"
      "a.txt: SHA224 = EA09AE9C C6768C50 FCEE903E D054556E 5BFC8347 907F1259 8AA24193\n"
      "a.txt: SHA256 = 2CF24DBA 5FB0A30E 26E83B2A C5B9E29E 1B161E5C 1FA7425E 73043362\n"
      "                938B9824\n"
      "a.txt: SHA384 = 59E17487 77448C69 DE6B800D 7A33BBFB 9FF1B463 E44354C3 553BCDB9\n"
      "                C666FA90 125A3C79 F90397BD F5F6A13D E828684F\n"
      "a.txt: SHA512 = 9B71D224 BD62F378 5D96D46A D3EA3D73 319BFBC2 890CAADA E2DFF725\n"
      "                19673CA7 2323C3D9 9BA5C11D 7C7ACC6E 14B8C5DA 0C466347 5C2E5C3A\n"
      "                DEF46F73 BCDEC043\n"
      "b c.txt:    MD5 = 7D 79 30 37 A0 76 01 86  57 4B 02 82 F2 F4 35 E7\n"
      "b c.txt:   SHA1 = 7C21 1433 F020 7159 7741  E6FF 5A8E A347 89AB BF43\n"
      "b c.txt: RMD160 = DBD3 2A04 286F 4867 6F23  08FB CF30 CC32 0228 6DE7\n"
      "b c.txt: SHA224 = 06D2DBDB 71973E31 E4F1DF3D 7001FA7D E268AA72 FCB1F6F9\n"
      "                  EA37E0E5\n"
      "b c.txt: SHA256 = 486EA462 24D1BB4F B680F34F 7C9AD96A 8F24EC88 BE73EA8E\n"
      "                  5A6C6526 0E9CB8A7\n"
      "b c.txt: SHA384 = A4D102BB 2A39B6F1 D9E481EF 1A16B894 8A0DF2B5 94FD031B\n"
      "                  AD6F201F BD6B0656 846A6E58 A30AA57F F34D912E 7D3EA185\n"
      "b c.txt: SHA512 = 11853DF4 0F4B2B91 9D3815F6 4792E58D 08663767 A494BCBB\n"
      "                  38C0B238 9D9140BB B170281B 4A847BE7 757BDE12 C9CD0054\n"
      "                  CE3652D0 AD3A1A0C 92BABB69 798246EE\n",
      Format::Listing,
      Sum{"a.txt", A::Md5, "5d41402abc4b2a76b9719d911017c592"},
      Sum{"a.txt", A::Sha1, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"},
      Sum{"a.txt", A::Ripemd160, "108f07b8382412612c048d07d13f814118445acd"},
      Sum{"a.txt", A::Sha224, "ea09ae9cc6768c50fcee903ed054556e5bfc8347907f12598aa24193"},
      Sum{"a.txt", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"},
      Sum{"a.txt", A::Sha384, "59e1748777448c69de6b800d7a33bbfb9ff1b463e44354c3553bcdb9c666fa90125a3c79f90397bdf5f6a13de828684f"},
      Sum{"a.txt", A::Sha512, "9b71d224bd62f3785d96d46ad3ea3d73319bfbc2890caadae2dff72519673ca72323c3d99ba5c11d7c7acc6e14b8c5da0c4663475c2e5c3adef46f73bcdec043"},
      Sum{"b c.txt", A::Md5, "7d793037a0760186574b0282f2f435e7"},
      Sum{"b c.txt", A::Sha1, "7c211433f02071597741e6ff5a8ea34789abbf43"},
      Sum{"b c.txt", A::Ripemd160, "dbd32a04286f48676f2308fbcf30cc3202286de7"},
      Sum{"b c.txt", A::Sha224, "06d2dbdb71973e31e4f1df3d7001fa7de268aa72fcb1f6f9ea37e0e5"},
      Sum{"b c.txt", A::Sha256, "486ea46224d1bb4fb680f34f7c9ad96a8f24ec88be73ea8e5a6c65260e9cb8a7"},
      Sum{"b c.txt", A::Sha384, "a4d102bb2a39b6f1d9e481ef1a16b8948a0df2b594fd031bad6f201fbd6b0656846a6e58a30aa57ff34d912e7d3ea185"},
      Sum{"b c.txt", A::Sha512, "11853df40f4b2b919d3815f64792e58d08663767a494bcbb38c0b2389d9140bbb170281b4a847be7757bde12c9cd0054ce3652d0ad3a1a0c92babb69798246ee"}
    );

    Reject(
      "gpg --with-colons --print-md sha256 a.txt",
      "a.txt:8:2CF24DBA5FB0A30E26E83B2AC5B9E29E1B161E5C1FA7425E73043362938B9824:\n"
    );
  }

  void TestRHash() {
    Accept(
      "rhash a.txt \"b c.txt\"",
      "; Generated by RHash v1.4.6 on 2026-12-08 at 23:58.59\n"
      "; Written by Kravchenko Aleksey (Akademgorodok) - http://rhash.sf.net/\n"
      ";\n"
      ";            5  23:52.47 2026-12-08 a.txt\n"
      ";            5  23:52.47 2026-12-08 b c.txt\n"
      "a.txt 3610A686\n"
      "b c.txt 3A771143\n",
      Format::Sfv,
      Sum{"a.txt", A::Unknown, "3610a686"},
      Sum{"b c.txt", A::Unknown, "3a771143"}
    );

    Accept(
      "rhash -r .",
      "; Generated by RHash v1.4.6 on 2026-12-08 at 23:58.59\n"
      "; Written by Kravchenko Aleksey (Akademgorodok) - http://rhash.sf.net/\n"
      ";\n"
      ";            5  23:52.47 2026-12-08 a.txt\n"
      ";            5  23:52.47 2026-12-08 b c.txt\n"
      ";            0  23:52.47 2026-12-08 a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso\n"
      ";            5  23:52.47 2026-12-08 dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin\n"
      "a.txt 3610A686\n"
      "b c.txt 3A771143\n"
      "a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso 00000000\n"
      "dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin 3610A686\n",
      Format::Sfv,
      Sum{"a.txt", A::Unknown, "3610a686"},
      Sum{"b c.txt", A::Unknown, "3a771143"},
      Sum{"a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso", A::Unknown, "00000000"},
      Sum{"dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Unknown, "3610a686"}
    );

    Accept(
      "rhash --md5 a.txt \"b c.txt\"",
      "5d41402abc4b2a76b9719d911017c592  a.txt\n"
      "7d793037a0760186574b0282f2f435e7  b c.txt\n",
      Format::Sums,
      Sum{"a.txt", A::Unknown, "5d41402abc4b2a76b9719d911017c592"},
      Sum{"b c.txt", A::Unknown, "7d793037a0760186574b0282f2f435e7"}
    );

    Accept(
      "rhash --sfv --md5 --sha1 a.txt \"b c.txt\"",
      "; Generated by RHash v1.4.6 on 2026-12-08 at 23:58.59\n"
      "; Written by Kravchenko Aleksey (Akademgorodok) - http://rhash.sf.net/\n"
      ";\n"
      ";            5  23:52.47 2026-12-08 a.txt\n"
      ";            5  23:52.47 2026-12-08 b c.txt\n"
      "a.txt 5D41402ABC4B2A76B9719D911017C592 AAF4C61DDCC5E8A2DABEDE0F3B482CD9AEA9434D\n"
      "b c.txt 7D793037A0760186574B0282F2F435E7 7C211433F02071597741E6FF5A8EA34789ABBF43\n",
      Format::Sfv,
      Sum{"a.txt", A::Unknown, "5d41402abc4b2a76b9719d911017c592"},
      Sum{"a.txt", A::Unknown, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"},
      Sum{"b c.txt", A::Unknown, "7d793037a0760186574b0282f2f435e7"},
      Sum{"b c.txt", A::Unknown, "7c211433f02071597741e6ff5a8ea34789abbf43"}
    );

    Accept(
      "rhash --simple --crc32 --md5 --sha1 a.txt \"b c.txt\"",
      "a.txt 3610a686 5d41402abc4b2a76b9719d911017c592 aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d\n"
      "b c.txt 3a771143 7d793037a0760186574b0282f2f435e7 7c211433f02071597741e6ff5a8ea34789abbf43\n",
      Format::Sfv,
      Sum{"a.txt", A::Unknown, "3610a686"},
      Sum{"a.txt", A::Unknown, "5d41402abc4b2a76b9719d911017c592"},
      Sum{"a.txt", A::Unknown, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"},
      Sum{"b c.txt", A::Unknown, "3a771143"},
      Sum{"b c.txt", A::Unknown, "7d793037a0760186574b0282f2f435e7"},
      Sum{"b c.txt", A::Unknown, "7c211433f02071597741e6ff5a8ea34789abbf43"}
    );

    Accept(
      "rhash --sha3-256 --blake2b --blake3 a.txt",
      "a.txt 3338be694f50c5f338814986cdf0686453a888b84f424d792af4b9202398f392 e4cfa39a3d37be31c59609e807970799caa68a19bfaa15135f165085e01d41a65ba1e1b146aeb6bd0092b49eac214c103ccfa3a365954bbbe52f74a2b3620c94 ea8f163db38682925e4491c5e58d4bb3506ef8c14eb78a86e908c5624a67200f\n",
      Format::Sfv,
      Sum{"a.txt", A::Unknown, "3338be694f50c5f338814986cdf0686453a888b84f424d792af4b9202398f392"},
      Sum{"a.txt", A::Unknown, "e4cfa39a3d37be31c59609e807970799caa68a19bfaa15135f165085e01d41a65ba1e1b146aeb6bd0092b49eac214c103ccfa3a365954bbbe52f74a2b3620c94"},
      Sum{"a.txt", A::Unknown, "ea8f163db38682925e4491c5e58d4bb3506ef8c14eb78a86e908c5624a67200f"}
    );

    Accept(
      "rhash --base32 --sha1 --tth a.txt",
      "a.txt vl2mmho4yxukfwv63yhtwsbm3gxksq2n hghpjwcdkpf6b6bruzcbr4ybfjkbsskhe4mg53i\n",
      Format::Sfv,
      Sum{"a.txt", A::Unknown, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"},
      Sum{"a.txt", A::Unknown, "398ef4d84353cbe0f831a64418f3012a5419494727186eed"}
    );

    Accept(
      "rhash --base64 --sha256 --md5 a.txt",
      "a.txt XUFAKrxLKna5cZ2REBfFkg== LPJNul+wow4m6DsqxbninhsWHlwfp0JecwQzYpOLmCQ=\n",
      Format::Sfv,
      Sum{"a.txt", A::Unknown, "5d41402abc4b2a76b9719d911017c592"},
      Sum{"a.txt", A::Unknown, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"}
    );

    Accept(
      "rhash --bsd --sha256 --sha1 --crc32 a.txt \"b c.txt\"",
      "CRC32 (a.txt) = 3610a686\n"
      "SHA1  (a.txt) = aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d\n"
      "SHA256 (a.txt) = 2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824\n"
      "CRC32 (b c.txt) = 3a771143\n"
      "SHA1  (b c.txt) = 7c211433f02071597741e6ff5a8ea34789abbf43\n"
      "SHA256 (b c.txt) = 486ea46224d1bb4fb680f34f7c9ad96a8f24ec88be73ea8e5a6c65260e9cb8a7\n",
      Format::Sums,
      Sum{"a.txt", A::Crc32, "3610a686"},
      Sum{"a.txt", A::Sha1, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"},
      Sum{"a.txt", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"},
      Sum{"b c.txt", A::Crc32, "3a771143"},
      Sum{"b c.txt", A::Sha1, "7c211433f02071597741e6ff5a8ea34789abbf43"},
      Sum{"b c.txt", A::Sha256, "486ea46224d1bb4fb680f34f7c9ad96a8f24ec88be73ea8e5a6c65260e9cb8a7"}
    );

    Accept(
      "rhash --bsd -a a.txt",
      "CRC32 (a.txt) = 3610a686\n"
      "MD4   (a.txt) = 866437cb7a794bce2b727acc0362ee27\n"
      "MD5   (a.txt) = 5d41402abc4b2a76b9719d911017c592\n"
      "SHA1  (a.txt) = aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d\n"
      "TIGER (a.txt) = 2cfd7f6f336288a7f2741b9bf874388a54026639cadb7bf2\n"
      "TTH   (a.txt) = hghpjwcdkpf6b6bruzcbr4ybfjkbsskhe4mg53i\n"
      "BTIH  (a.txt) = de3edc1dfa1958affac1dbdc8f34d4d6dac43f00\n"
      "ED2K  (a.txt) = 866437cb7a794bce2b727acc0362ee27\n"
      "AICH  (a.txt) = vl2mmho4yxukfwv63yhtwsbm3gxksq2n\n"
      "WHIRLPOOL (a.txt) = 0a25f55d7308eca6b9567a7ed3bd1b46327f0f1ffdc804dd8bb5af40e88d78b88df0d002a89e2fdbd5876c523f1b67bc44e9f87047598e7548298ea1c81cfd73\n"
      "RMD160 (a.txt) = 108f07b8382412612c048d07d13f814118445acd\n"
      "GOST94 (a.txt) = a7eb5d08ddf2363f1ea0317a803fcef81d33863c8b2f9f6d7d14951d229f4567\n"
      "GOST94-CRYPTOPRO (a.txt) = 92ea6ddbaf40020df3651f278fd7151217a24aa8d22ebd2519cfd4d89e6450ea\n"
      "HAS-160 (a.txt) = 5b652a0afa4fbca58c52603a3f04ccc7939844ab\n"
      "GOST12-256 (a.txt) = 3fb0700a41ce6e41413ba764f98bf2135ba6ded516bea2fae8429cc5bdd46d6d\n"
      "GOST12-512 (a.txt) = 8df414260966beb7b34d920763079e15df1f63297eb3dd4311e8b585d4bf2f5923214f1dfed3fdee4aaf018330a12acde0efcc338eb52922f3e571212d42c8de\n"
      "SHA224 (a.txt) = ea09ae9cc6768c50fcee903ed054556e5bfc8347907f12598aa24193\n"
      "SHA256 (a.txt) = 2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824\n"
      "SHA384 (a.txt) = 59e1748777448c69de6b800d7a33bbfb9ff1b463e44354c3553bcdb9c666fa90125a3c79f90397bdf5f6a13de828684f\n"
      "SHA512 (a.txt) = 9b71d224bd62f3785d96d46ad3ea3d73319bfbc2890caadae2dff72519673ca72323c3d99ba5c11d7c7acc6e14b8c5da0c4663475c2e5c3adef46f73bcdec043\n"
      "EDON-R256 (a.txt) = 15a33c397439b55e16f18ce096510788104f7d2f6cd512edfcda44cf514bfbdf\n"
      "EDON-R512 (a.txt) = b3acc069e340bb48d6832be2ef45a9024b139efc9b4b987780d5a84192917100d76e98df33c27de65c3771ddf6b1fc860a2224c2c3da40e6ab21fd99e999bc8b\n"
      "SHA3-224 (a.txt) = b87f88c72702fff1748e58b87e9141a42c0dbedc29a78cb0d4a5cd81\n"
      "SHA3-256 (a.txt) = 3338be694f50c5f338814986cdf0686453a888b84f424d792af4b9202398f392\n"
      "SHA3-384 (a.txt) = 720aea11019ef06440fbf05d87aa24680a2153df3907b23631e7177ce620fa1330ff07c0fddee54699a4c3ee0ee9d887\n"
      "SHA3-512 (a.txt) = 75d527c368f2efe848ecf6b073a36767800805e9eef2b1857d5f984f036eb6df891d75f72d9b154518c1cd58835286d1da9a38deba3de98b5a53e5ed78a84976\n"
      "CRC32C (a.txt) = 9a71bb4c\n"
      "SNEFRU-128 (a.txt) = bdee67c258643765ac85389eccf8641f\n"
      "SNEFRU-256 (a.txt) = 7c5f22b1a92d9470efea37ec6ed00b2357a4ce3c41aa6e28e3b84057465dbb56\n"
      "BLAKE2s (a.txt) = 19213bacc58dee6dbde3ceb9a47cbb330b3d86f8cca8997eb00be456f140ca25\n"
      "BLAKE2b (a.txt) = e4cfa39a3d37be31c59609e807970799caa68a19bfaa15135f165085e01d41a65ba1e1b146aeb6bd0092b49eac214c103ccfa3a365954bbbe52f74a2b3620c94\n"
      "BLAKE3 (a.txt) = ea8f163db38682925e4491c5e58d4bb3506ef8c14eb78a86e908c5624a67200f\n",
      Format::Sums,
      Sum{"a.txt", A::Crc32, "3610a686"},
      Sum{"a.txt", A::Md4, "866437cb7a794bce2b727acc0362ee27"},
      Sum{"a.txt", A::Md5, "5d41402abc4b2a76b9719d911017c592"},
      Sum{"a.txt", A::Sha1, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"},
      Sum{"a.txt", A::Tiger, "2cfd7f6f336288a7f2741b9bf874388a54026639cadb7bf2"},
      Sum{"a.txt", A::Tth, "398ef4d84353cbe0f831a64418f3012a5419494727186eed"},
      Sum{"a.txt", A::Btih, "de3edc1dfa1958affac1dbdc8f34d4d6dac43f00"},
      Sum{"a.txt", A::Ed2k, "866437cb7a794bce2b727acc0362ee27"},
      Sum{"a.txt", A::Aich, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"},
      Sum{"a.txt", A::Whirlpool, "0a25f55d7308eca6b9567a7ed3bd1b46327f0f1ffdc804dd8bb5af40e88d78b88df0d002a89e2fdbd5876c523f1b67bc44e9f87047598e7548298ea1c81cfd73"},
      Sum{"a.txt", A::Ripemd160, "108f07b8382412612c048d07d13f814118445acd"},
      Sum{"a.txt", A::Gost94, "a7eb5d08ddf2363f1ea0317a803fcef81d33863c8b2f9f6d7d14951d229f4567"},
      Sum{"a.txt", A::Gost94, "92ea6ddbaf40020df3651f278fd7151217a24aa8d22ebd2519cfd4d89e6450ea"},
      Sum{"a.txt", A::Has160, "5b652a0afa4fbca58c52603a3f04ccc7939844ab"},
      Sum{"a.txt", A::Streebog256, "3fb0700a41ce6e41413ba764f98bf2135ba6ded516bea2fae8429cc5bdd46d6d"},
      Sum{"a.txt", A::Streebog512, "8df414260966beb7b34d920763079e15df1f63297eb3dd4311e8b585d4bf2f5923214f1dfed3fdee4aaf018330a12acde0efcc338eb52922f3e571212d42c8de"},
      Sum{"a.txt", A::Sha224, "ea09ae9cc6768c50fcee903ed054556e5bfc8347907f12598aa24193"},
      Sum{"a.txt", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"},
      Sum{"a.txt", A::Sha384, "59e1748777448c69de6b800d7a33bbfb9ff1b463e44354c3553bcdb9c666fa90125a3c79f90397bdf5f6a13de828684f"},
      Sum{"a.txt", A::Sha512, "9b71d224bd62f3785d96d46ad3ea3d73319bfbc2890caadae2dff72519673ca72323c3d99ba5c11d7c7acc6e14b8c5da0c4663475c2e5c3adef46f73bcdec043"},
      Sum{"a.txt", A::EdonR256, "15a33c397439b55e16f18ce096510788104f7d2f6cd512edfcda44cf514bfbdf"},
      Sum{"a.txt", A::EdonR512, "b3acc069e340bb48d6832be2ef45a9024b139efc9b4b987780d5a84192917100d76e98df33c27de65c3771ddf6b1fc860a2224c2c3da40e6ab21fd99e999bc8b"},
      Sum{"a.txt", A::Sha3_224, "b87f88c72702fff1748e58b87e9141a42c0dbedc29a78cb0d4a5cd81"},
      Sum{"a.txt", A::Sha3_256, "3338be694f50c5f338814986cdf0686453a888b84f424d792af4b9202398f392"},
      Sum{"a.txt", A::Sha3_384, "720aea11019ef06440fbf05d87aa24680a2153df3907b23631e7177ce620fa1330ff07c0fddee54699a4c3ee0ee9d887"},
      Sum{"a.txt", A::Sha3_512, "75d527c368f2efe848ecf6b073a36767800805e9eef2b1857d5f984f036eb6df891d75f72d9b154518c1cd58835286d1da9a38deba3de98b5a53e5ed78a84976"},
      Sum{"a.txt", A::Crc32c, "9a71bb4c"},
      Sum{"a.txt", A::Snefru128, "bdee67c258643765ac85389eccf8641f"},
      Sum{"a.txt", A::Snefru256, "7c5f22b1a92d9470efea37ec6ed00b2357a4ce3c41aa6e28e3b84057465dbb56"},
      Sum{"a.txt", A::Blake2s, "19213bacc58dee6dbde3ceb9a47cbb330b3d86f8cca8997eb00be456f140ca25"},
      Sum{"a.txt", A::Blake2b, "e4cfa39a3d37be31c59609e807970799caa68a19bfaa15135f165085e01d41a65ba1e1b146aeb6bd0092b49eac214c103ccfa3a365954bbbe52f74a2b3620c94"},
      Sum{"a.txt", A::Blake3, "ea8f163db38682925e4491c5e58d4bb3506ef8c14eb78a86e908c5624a67200f"}
    );

    Accept(
      "rhash --bsd --base64 --sha256 a.txt",
      "SHA256 (a.txt) = LPJNul+wow4m6DsqxbninhsWHlwfp0JecwQzYpOLmCQ=\n",
      Format::Sums,
      Sum{"a.txt", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"}
    );

    Accept(
      "rhash --magnet a.txt \"b c.txt\"",
      "magnet:?xl=5&dn=a.txt&xt=urn:tree:tiger:hghpjwcdkpf6b6bruzcbr4ybfjkbsskhe4mg53i&xt=urn:ed2k:866437cb7a794bce2b727acc0362ee27&xt=urn:aich:vl2mmho4yxukfwv63yhtwsbm3gxksq2n\n"
      "magnet:?xl=5&dn=b%20c.txt&xt=urn:tree:tiger:ptb6uf644je3oaoaxnwwf5lyswqvknjjyilqgay&xt=urn:ed2k:28c9206d53e82b9cf93411add162acc1&xt=urn:aich:pqqrim7qebyvs52b437vvdvdi6e2xp2d\n",
      Format::Links,
      Sum{"a.txt", A::Tth, "398ef4d84353cbe0f831a64418f3012a5419494727186eed"},
      Sum{"a.txt", A::Ed2k, "866437cb7a794bce2b727acc0362ee27"},
      Sum{"a.txt", A::Aich, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"},
      Sum{"b c.txt", A::Tth, "7cc3ea17dce249b701c0bb6d62f57895a1553529c2170303"},
      Sum{"b c.txt", A::Ed2k, "28c9206d53e82b9cf93411add162acc1"},
      Sum{"b c.txt", A::Aich, "7c211433f02071597741e6ff5a8ea34789abbf43"}
    );

    Accept(
      "rhash --magnet --sha1 --tth --ed2k --md5 --crc32 --sha256 --aich --btih \"dir/na\303\257ve \321\204\320\260\320\271\320\273.bin\"",
      "magnet:?xl=5&dn=na%c3%afve%20%d1%84%d0%b0%d0%b9%d0%bb.bin&xt=urn:crc32:3610a686&xt=urn:md5:5d41402abc4b2a76b9719d911017c592&xt=urn:sha1:vl2mmho4yxukfwv63yhtwsbm3gxksq2n&xt=urn:tree:tiger:hghpjwcdkpf6b6bruzcbr4ybfjkbsskhe4mg53i&xt=urn:btih:7af3d1c3e07301c39a1971b81b2912aaa14981c7&xt=urn:ed2k:866437cb7a794bce2b727acc0362ee27&xt=urn:aich:vl2mmho4yxukfwv63yhtwsbm3gxksq2n&xt=urn:sha256:2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824\n",
      Format::Links,
      Sum{"na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Crc32, "3610a686"},
      Sum{"na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Md5, "5d41402abc4b2a76b9719d911017c592"},
      Sum{"na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Sha1, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"},
      Sum{"na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Tth, "398ef4d84353cbe0f831a64418f3012a5419494727186eed"},
      Sum{"na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Ed2k, "866437cb7a794bce2b727acc0362ee27"},
      Sum{"na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Aich, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"},
      Sum{"na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"}
    );

    Accept(
      "rhash --ed2k-link a.txt \"b c.txt\" \"dir/na\303\257ve \321\204\320\260\320\271\320\273.bin\"",
      "ed2k://|file|a.txt|5|866437cb7a794bce2b727acc0362ee27|h=vl2mmho4yxukfwv63yhtwsbm3gxksq2n|/\n"
      "ed2k://|file|b%20c.txt|5|28c9206d53e82b9cf93411add162acc1|h=pqqrim7qebyvs52b437vvdvdi6e2xp2d|/\n"
      "ed2k://|file|na%c3%afve%20%d1%84%d0%b0%d0%b9%d0%bb.bin|5|866437cb7a794bce2b727acc0362ee27|h=vl2mmho4yxukfwv63yhtwsbm3gxksq2n|/\n",
      Format::Links,
      Sum{"a.txt", A::Ed2k, "866437cb7a794bce2b727acc0362ee27"},
      Sum{"a.txt", A::Aich, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"},
      Sum{"b c.txt", A::Ed2k, "28c9206d53e82b9cf93411add162acc1"},
      Sum{"b c.txt", A::Aich, "7c211433f02071597741e6ff5a8ea34789abbf43"},
      Sum{"na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Ed2k, "866437cb7a794bce2b727acc0362ee27"},
      Sum{"na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Aich, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"}
    );
  }

  void TestHashDeep() {
    Accept(
      "hashdeep64 -r .",
      "%%%% HASHDEEP-1.0\n"
      "%%%% size,md5,sha256,filename\n"
      "## Invoked from: C:\\hashes\n"
      "## C:\\hashes> C:\\tools\\hashdeep\\md5deep-4.4\\hashdeep64.exe -r .\n"
      "## \n"
      "0,d41d8cd98f00b204e9800998ecf8427e,e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855,C:\\hashes\\a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso\n"
      "5,7d793037a0760186574b0282f2f435e7,486ea46224d1bb4fb680f34f7c9ad96a8f24ec88be73ea8e5a6c65260e9cb8a7,C:\\hashes\\b c.txt\n"
      "5,5d41402abc4b2a76b9719d911017c592,2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824,C:\\hashes\\a.txt\n"
      "5,5d41402abc4b2a76b9719d911017c592,2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824,C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin\n",
      Format::Delimited,
      Sum{"C:\\hashes\\a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso", A::Md5, "d41d8cd98f00b204e9800998ecf8427e"},
      Sum{"C:\\hashes\\a folder with quite a long name\\another folder with quite a long name\\the file with a long name.iso", A::Sha256, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
      Sum{"C:\\hashes\\b c.txt", A::Md5, "7d793037a0760186574b0282f2f435e7"},
      Sum{"C:\\hashes\\b c.txt", A::Sha256, "486ea46224d1bb4fb680f34f7c9ad96a8f24ec88be73ea8e5a6c65260e9cb8a7"},
      Sum{"C:\\hashes\\a.txt", A::Md5, "5d41402abc4b2a76b9719d911017c592"},
      Sum{"C:\\hashes\\a.txt", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"},
      Sum{"C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Md5, "5d41402abc4b2a76b9719d911017c592"},
      Sum{"C:\\hashes\\dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"}
    );

    Accept(
      "hashdeep64 -c md5,sha1,sha256,tiger,whirlpool a.txt",
      "%%%% HASHDEEP-1.0\n"
      "%%%% size,md5,sha1,sha256,tiger,whirlpool,filename\n"
      "## Invoked from: C:\\hashes\n"
      "## C:\\hashes> C:\\tools\\hashdeep\\md5deep-4.4\\hashdeep64.exe -c md5,sha1,sha256,tiger,whirlpool a.txt\n"
      "## \n"
      "5,5d41402abc4b2a76b9719d911017c592,aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d,2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824,2cfd7f6f336288a7f2741b9bf874388a54026639cadb7bf2,0a25f55d7308eca6b9567a7ed3bd1b46327f0f1ffdc804dd8bb5af40e88d78b88df0d002a89e2fdbd5876c523f1b67bc44e9f87047598e7548298ea1c81cfd73,C:\\hashes\\a.txt\n",
      Format::Delimited,
      Sum{"C:\\hashes\\a.txt", A::Md5, "5d41402abc4b2a76b9719d911017c592"},
      Sum{"C:\\hashes\\a.txt", A::Sha1, "aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d"},
      Sum{"C:\\hashes\\a.txt", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"},
      Sum{"C:\\hashes\\a.txt", A::Tiger, "2cfd7f6f336288a7f2741b9bf874388a54026639cadb7bf2"},
      Sum{"C:\\hashes\\a.txt", A::Whirlpool, "0a25f55d7308eca6b9567a7ed3bd1b46327f0f1ffdc804dd8bb5af40e88d78b88df0d002a89e2fdbd5876c523f1b67bc44e9f87047598e7548298ea1c81cfd73"}
    );

    Accept(
      "hashdeep64 -l -c sha256 a.txt \"b c.txt\"",
      "%%%% HASHDEEP-1.0\n"
      "%%%% size,sha256,filename\n"
      "## Invoked from: C:\\hashes\n"
      "## C:\\hashes> C:\\tools\\hashdeep\\md5deep-4.4\\hashdeep64.exe -l -c sha256 a.txt b c.txt\n"
      "## \n"
      "5,2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824,a.txt\n"
      "5,486ea46224d1bb4fb680f34f7c9ad96a8f24ec88be73ea8e5a6c65260e9cb8a7,b c.txt\n",
      Format::Delimited,
      Sum{"a.txt", A::Sha256, "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"},
      Sum{"b c.txt", A::Sha256, "486ea46224d1bb4fb680f34f7c9ad96a8f24ec88be73ea8e5a6c65260e9cb8a7"}
    );

    Accept(
      "md5deep64 a.txt \"b c.txt\"",
      "5d41402abc4b2a76b9719d911017c592  C:\\hashes\\a.txt\n"
      "7d793037a0760186574b0282f2f435e7  C:\\hashes\\b c.txt\n",
      Format::Sums,
      Sum{"C:\\hashes\\a.txt", A::Unknown, "5d41402abc4b2a76b9719d911017c592"},
      Sum{"C:\\hashes\\b c.txt", A::Unknown, "7d793037a0760186574b0282f2f435e7"}
    );

    Accept(
      "md5deep64 -z -l a.txt \"b c.txt\"",
      "         5  7d793037a0760186574b0282f2f435e7  b c.txt\n"
      "         5  5d41402abc4b2a76b9719d911017c592  a.txt\n",
      Format::Sums,
      Sum{"b c.txt", A::Unknown, "7d793037a0760186574b0282f2f435e7"},
      Sum{"a.txt", A::Unknown, "5d41402abc4b2a76b9719d911017c592"}
    );

    Accept(
      "md5deep64 -k -l a.txt",
      "5d41402abc4b2a76b9719d911017c592 *a.txt\n",
      Format::Sums,
      Sum{"a.txt", A::Unknown, "5d41402abc4b2a76b9719d911017c592"}
    );

    Accept(
      "md5deep64 -q a.txt",
      "5d41402abc4b2a76b9719d911017c592  \n",
      Format::Digests,
      Sum{"", A::Unknown, "5d41402abc4b2a76b9719d911017c592"}
    );
  }

  void TestXxhSum() {
    Accept(
      "xxhsum a.txt \"b c.txt\"",
      "26c7827d889f6da3  a.txt\n"
      "e778fbfe66ee51ef  b c.txt\n",
      Format::Sums,
      Sum{"a.txt", A::Unknown, "26c7827d889f6da3"},
      Sum{"b c.txt", A::Unknown, "e778fbfe66ee51ef"}
    );

    Accept(
      "xxhsum -H0 a.txt",
      "fb0077f9  a.txt\n",
      Format::Sums,
      Sum{"a.txt", A::Unknown, "fb0077f9"}
    );

    Accept(
      "xxhsum -H2 a.txt",
      "b5e9c1ad071b3e7fc779cfaa5e523818  a.txt\n",
      Format::Sums,
      Sum{"a.txt", A::Unknown, "b5e9c1ad071b3e7fc779cfaa5e523818"}
    );

    Accept(
      "xxhsum -H3 a.txt",
      "XXH3_9555e8555c62dcfd  a.txt\n",
      Format::Sums,
      Sum{"a.txt", A::Xxh3_64, "9555e8555c62dcfd"}
    );

    Accept(
      "xxhsum --tag a.txt \"b c.txt\"",
      "XXH64 (a.txt) = 26c7827d889f6da3\n"
      "XXH64 (b c.txt) = e778fbfe66ee51ef\n",
      Format::Sums,
      Sum{"a.txt", A::Xxh64, "26c7827d889f6da3"},
      Sum{"b c.txt", A::Xxh64, "e778fbfe66ee51ef"}
    );

    Accept(
      "xxhsum -H0 --tag a.txt",
      "XXH32 (a.txt) = fb0077f9\n",
      Format::Sums,
      Sum{"a.txt", A::Xxh32, "fb0077f9"}
    );

    Accept(
      "xxhsum -H2 --tag a.txt",
      "XXH128 (a.txt) = b5e9c1ad071b3e7fc779cfaa5e523818\n",
      Format::Sums,
      Sum{"a.txt", A::Xxh3_128, "b5e9c1ad071b3e7fc779cfaa5e523818"}
    );

    Accept(
      "xxhsum -H3 --tag a.txt",
      "XXH3 (a.txt) = 9555e8555c62dcfd\n",
      Format::Sums,
      Sum{"a.txt", A::Xxh3_64, "9555e8555c62dcfd"}
    );

    Accept(
      "xxhsum --little-endian --tag a.txt",
      "XXH64_LE (a.txt) = a36d9f887d82c726\n",
      Format::Sums,
      Sum{"a.txt", A::Xxh64, "26c7827d889f6da3"}
    );

    Accept(
      "xxhsum 'dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin'",
      "\\26c7827d889f6da3  dir\\\\na\303\257ve \321\204\320\260\320\271\320\273.bin\n",
      Format::Sums,
      Sum{"dir\\na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Unknown, "26c7827d889f6da3"}
    );
  }

  void TestB3Sum() {
    Accept(
      "b3sum a.txt \"b c.txt\" \"dir/na\303\257ve \321\204\320\260\320\271\320\273.bin\"",
      "ea8f163db38682925e4491c5e58d4bb3506ef8c14eb78a86e908c5624a67200f  a.txt\n"
      "d7894ae9716d38d2dfad0ec55424ca321ee12453d51f1b3adeb77d0475ed988c  b c.txt\n"
      "ea8f163db38682925e4491c5e58d4bb3506ef8c14eb78a86e908c5624a67200f  dir/na\303\257ve \321\204\320\260\320\271\320\273.bin\n",
      Format::Sums,
      Sum{"a.txt", A::Unknown, "ea8f163db38682925e4491c5e58d4bb3506ef8c14eb78a86e908c5624a67200f"},
      Sum{"b c.txt", A::Unknown, "d7894ae9716d38d2dfad0ec55424ca321ee12453d51f1b3adeb77d0475ed988c"},
      Sum{"dir/na\303\257ve \321\204\320\260\320\271\320\273.bin", A::Unknown, "ea8f163db38682925e4491c5e58d4bb3506ef8c14eb78a86e908c5624a67200f"}
    );

    Accept(
      "b3sum --tag a.txt \"b c.txt\"",
      "BLAKE3 (a.txt) = ea8f163db38682925e4491c5e58d4bb3506ef8c14eb78a86e908c5624a67200f\n"
      "BLAKE3 (b c.txt) = d7894ae9716d38d2dfad0ec55424ca321ee12453d51f1b3adeb77d0475ed988c\n",
      Format::Sums,
      Sum{"a.txt", A::Blake3, "ea8f163db38682925e4491c5e58d4bb3506ef8c14eb78a86e908c5624a67200f"},
      Sum{"b c.txt", A::Blake3, "d7894ae9716d38d2dfad0ec55424ca321ee12453d51f1b3adeb77d0475ed988c"}
    );

    Accept(
      "b3sum -l 64 a.txt",
      "ea8f163db38682925e4491c5e58d4bb3506ef8c14eb78a86e908c5624a67200fe992405f0d785b599a2e3387f6d34d01faccfeb22fb697ef3fd53541241a338c  a.txt\n",
      Format::Sums,
      Sum{"a.txt", A::Unknown, "ea8f163db38682925e4491c5e58d4bb3506ef8c14eb78a86e908c5624a67200fe992405f0d785b599a2e3387f6d34d01faccfeb22fb697ef3fd53541241a338c"}
    );

    Accept(
      "b3sum --no-names a.txt",
      "ea8f163db38682925e4491c5e58d4bb3506ef8c14eb78a86e908c5624a67200f\n",
      Format::Digests,
      Sum{"", A::Unknown, "ea8f163db38682925e4491c5e58d4bb3506ef8c14eb78a86e908c5624a67200f"}
    );
  }

} // namespace

void test::TestTools() {
  TestPowerShell();
  TestCertUtil();
  TestSevenZip();
  TestCoreutils();
  TestOpenSsl();
  TestGpg();
  TestRHash();
  TestHashDeep();
  TestXxhSum();
  TestB3Sum();
}
