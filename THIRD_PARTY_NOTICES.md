# Third-Party Notices

Original Rhenium code and benchmark harnesses in `rhenium-lang/benchmarks` are dual-licensed under Apache-2.0 OR MIT (see [LICENSE-APACHE](LICENSE-APACHE) and [LICENSE-MIT](LICENSE-MIT)).

The scalar DEFLATE benchmark module (`zlib-scalar/src/zlib_deflate_scalar.rhn`) is a 1:1 mechanical scalar translation derived from upstream **zlib 1.2.11** (`deflate.c` and `trees.c`), and `zlib-scalar/src/zlib_checksum_scalar.rhn` includes a 1:1 scalar Adler-32 translation derived from `adler32.c`. Both retain the upstream zlib copyright and altered-source attribution below.

---

## Derived Source Attributions

### zlib 1.2.11 (`zlib-scalar/src/zlib_deflate_scalar.rhn`, `zlib-scalar/src/zlib_checksum_scalar.rhn`)

- **Upstream project:** [https://www.zlib.net/](https://www.zlib.net/)
- **Upstream version:** 1.2.11 (January 15, 2017)
- **Altered-source notice:** `zlib-scalar/src/zlib_deflate_scalar.rhn` is an altered Rhenium source version mechanically translated from zlib 1.2.11's `deflate.c` and `trees.c` (pure scalar, zero SIMD, verified SHA-256 bit-exact against upstream zlib 1.2.11 across levels 0–9). `zlib-scalar/src/zlib_checksum_scalar.rhn` includes a pure scalar `DO16`/`NMAX=5552` Adler-32 derived from `adler32.c` alongside a clean-room scalar slice-by-8 IEEE CRC-32. Neither file is the original C `zlib` software.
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

*(Note: `zlib-scalar/src/zlib_inflate_scalar.rhn` is a clean-room pure scalar Rhenium implementation of RFC 1950 / RFC 1951 decompression.)*

---

## External Reference Baseline (Not Vendored)

`zlib-scalar/bench_zlib_scalar.c` links against an external C `zlib` library (either system `-lz` or a user-supplied `ZLIB_SRC=/path/to/zlib-1.2.11` directory compiled with the matching C compiler and scalar flags). Upstream C `zlib` source is **not** vendored in this repository.
