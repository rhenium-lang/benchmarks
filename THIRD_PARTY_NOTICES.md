# Third-Party Notices

Original Rhenium code and benchmark harnesses in `rhenium-lang/benchmarks` are dual-licensed under Apache-2.0 OR MIT (see [LICENSE-APACHE](LICENSE-APACHE) and [LICENSE-MIT](LICENSE-MIT)).

The scalar DEFLATE benchmark module (`zlib-scalar/src/zlib_deflate_scalar.rhn`) is a 1:1 mechanical scalar translation derived from upstream **zlib 1.2.11** (`deflate.c` and `trees.c`), and `zlib-scalar/src/zlib_checksum_scalar.rhn` includes a 1:1 scalar Adler-32 translation derived from `adler32.c`. The scalar inflate module (`zlib-scalar/src/zlib_inflate_scalar.rhn`) is a pure-scalar variant of `rhenium-lang/libs/zlib/zlib_inflate.rhn` and retains the `libdeflate` (MIT) and `zlib` (Zlib) notices below.

---

## Derived & Reference Source Attributions

### 1. zlib 1.2.11 (`zlib-scalar/src/zlib_deflate_scalar.rhn`, `zlib-scalar/src/zlib_checksum_scalar.rhn`, `zlib-scalar/src/zlib_inflate_scalar.rhn`)

- **Upstream project:** [https://www.zlib.net/](https://www.zlib.net/)
- **Upstream version:** 1.2.11 (January 15, 2017)
- **Effective SPDX:** `(Apache-2.0 OR MIT) AND Zlib` (`zlib_deflate_scalar.rhn`, `zlib_checksum_scalar.rhn`); `(Apache-2.0 OR MIT) AND MIT AND Zlib` (`zlib_inflate_scalar.rhn`)
- **Altered-source notice:** `zlib-scalar/src/zlib_deflate_scalar.rhn` is an altered Rhenium source version mechanically translated from zlib 1.2.11's `deflate.c` and `trees.c` (pure scalar, zero SIMD, verified SHA-256 bit-exact against upstream zlib 1.2.11 across levels 0–9). `zlib-scalar/src/zlib_checksum_scalar.rhn` includes a pure scalar `DO16`/`NMAX=5552` Adler-32 derived from `adler32.c` alongside a scalar slice-by-8 IEEE CRC-32. `zlib-scalar/src/zlib_inflate_scalar.rhn` is a pure-scalar variant of `rhenium-lang/libs/zlib/zlib_inflate.rhn`. None of these files is the original C `zlib` software.
- **License:** zlib License (verbatim notice below, preserved unaltered per clause 3):

```text
Copyright (C) 1995-2017 Jean-loup Gailly and Mark Adler

This software is provided 'as-is', without any express or implied
warranty.  In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not
   claim that you wrote the original software. If you use this software
   in a product, an acknowledgment in the product documentation would be
   appreciated but is not required.
2. Altered source versions must be plainly marked as such, and must not be
   misrepresented as being the original software.
3. This notice may not be removed or altered from any source distribution.

Jean-loup Gailly        Mark Adler
jloup@gzip.org          madler@alumni.caltech.edu
```

### 2. Eric Biggers `libdeflate` (`zlib-scalar/src/zlib_inflate_scalar.rhn`)

- **Upstream project:** [https://github.com/ebiggers/libdeflate](https://github.com/ebiggers/libdeflate)
- **Effective SPDX:** `(Apache-2.0 OR MIT) AND MIT AND Zlib`
- **Attribution notice:** `zlib-scalar/src/zlib_inflate_scalar.rhn` is a pure-scalar variant of `rhenium-lang/libs/zlib/zlib_inflate.rhn`, drawing its fast inner Huffman lookup loop and predecoded primary table design from Eric Biggers' `libdeflate`.
- **License:** MIT License:

```text
Copyright 2016 Eric Biggers
Copyright 2024 Google LLC

Permission is hereby granted, free of charge, to any person
obtaining a copy of this software and associated documentation
files (the "Software"), to deal in the Software without
restriction, including without limitation the rights to use,
copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the
Software is furnished to do so, subject to the following
conditions:

The above copyright notice and this permission notice shall be
included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
OTHER DEALINGS IN THE SOFTWARE.
```

---

## External Reference Baselines & Corpora (Not Vendored)

No third-party C/C++ rival libraries or external benchmark datasets are vendored in this repository. Benchmark harnesses build against or read user-supplied external copies at benchmark time:

- **`zlib-scalar/`:** Links against system `-lz` or a user-supplied `ZLIB_SRC` directory (`zlib`, Zlib License).
- **`codecs/` rivals (`RIVALS_DIR`):** Builds user-supplied copies of `fast_float` (Apache-2.0 / MIT / BSL-1.0), `libdeflate` (MIT), `lz4` (BSD-2-Clause), and `simdjson` (Apache-2.0 / MIT), plus system `-lz` (`zlib`, Zlib License).
- **`codecs/` corpora (`CORPORA_DIR`):** Reads user-supplied local copies of the Silesia compression corpus and standard JSON benchmark files (`canada.json`, `citm_catalog.json`, `gsoc-2018.json`, `twitter.json`), verified by SHA-256 at runtime.
