Dependencies
============

These are the dependencies currently used by KristaTech Core. You can find instructions for installing them in the `build-*.md` file for your platform.

| Dependency | Version used | Minimum required | CVEs | Shared | [Bundled Qt library](https://doc.qt.io/qt-6/configure-options.html#third-party-libraries) |
| --- | --- | --- | --- | --- | --- |
| Berkeley DB | [4.8.30](https://www.oracle.com/technetwork/database/database-technologies/berkeleydb/downloads/index.html) | 4.8.x | No |  |  |
| blst (BLS12-381) | [0.3.17](https://github.com/supranational/blst/releases) | 0.3.13 | No |  |  |
| Boost | [1.92.0](https://www.boost.org/users/download/) | [1.57.0](https://github.com/bedri/KristaTech-KRISTA) | No |  |  |
| Clang |  | [5.0+](https://llvm.org/releases/download.html) (C++17 support) |  |  |  |
| CMake / Ninja | native build tools (`depends/packages/qt.mk` uses Ninja) |  |  |  |  |
| D-Bus | [1.14.10](https://cgit.freedesktop.org/dbus/dbus/tree/NEWS?h=dbus-1.14) |  | No | Yes |  |
| Expat | [2.11.0](https://libexpat.github.io/) |  | No | Yes |  |
| fontconfig | [2.16.0](https://www.freedesktop.org/software/fontconfig/release/) |  | No | Yes |  |
| FreeType | [2.15.0](https://download.savannah.gnu.org/releases/freetype) |  | No |  |  |
| GCC |  | [7.0+](https://gcc.gnu.org/) (C++17 support) |  |  |  |
| GMP | [6.3.0](https://gmplib.org/) | | No | | |
| HarfBuzz-NG |  |  |  |  |  |
| libevent | [2.1.13-stable](https://github.com/libevent/libevent/releases) | 2.0.22 | No |  |  |
| libjpeg |  |  |  |  | [Yes](https://github.com/bedri/KristaTech-KRISTA/blob/develop/depends/packages/qt.mk#L80) |
| libpng |  |  |  |  | [Yes](https://github.com/bedri/KristaTech-KRISTA/blob/develop/depends/packages/qt.mk#L79) |
| librsvg | |  |  |  |  |
| libsecp256k1 | [0.7.1](https://github.com/bitcoin-core/secp256k1) (bundled in `src/secp256k1`) |  | No |  |  |
| MiniUPnPc | [2.3.5](http://miniupnp.free.fr/files) |  | No |  |  |
| PCRE2 |  |  |  |  | [Yes](https://github.com/bedri/KristaTech-KRISTA/blob/develop/depends/packages/qt.mk#L82) |
| Python (tests) |  | [3.5](https://www.python.org/downloads) |  |  |  |
| qrencode | [4.1.1](https://fukuchi.org/works/qrencode) |  | No |  |  |
| Qt | [6.10.3](https://download.qt.io/archive/qt/6.10/) | 6.2.0 (`cmake` required) | No |  |  |
| SQLite3 | [3.46.1](https://sqlite.org/download.html) (static in `depends/packages/sqlite.mk`) | 3.7.17 | No |  |  |
| XCB / xcb-util / xcb-util-cursor | [1.14 / 0.4.x / 0.1.6](https://xcb.freedesktop.org/dist/) | 1.11 | No | Yes (libxcb) |  |
| libxkbcommon | [0.8.4](https://xkbcommon.org/) | 0.5.0 | No |  |  |
| ZeroMQ | [4.3.5](https://github.com/zeromq/libzmq/releases) | 4.0.0 | No |  |  |
| zlib | [1.4](https://zlib.net/) |  |  |  | No |

> **Zero OpenSSL Policy:** Since Faz 1 (modernization roadmap), KristaTech Core has completely removed OpenSSL (`libssl` / `libcrypto`) from all node, CLI, Qt, and test binaries (`NO_OPENSSL_LINKED`, `ZERO_OPENSSL_SYMBOLS`). Cryptographic primitives are handled directly by `libsecp256k1` `v0.7.1`, `blst` `0.3.17`, internal SHA-2/AES/ChaCha20-Poly1305/MuHash implementations, and modern OS/HW CSPRNG.

Controlling dependencies
------------------------
Some dependencies are not needed in all configurations. The following are some factors that affect the dependency list.

#### Options passed to `./configure`
* MiniUPnPc is not needed with `--with-miniupnpc=no`.
* Berkeley DB and SQLite3 are not needed with `--disable-wallet`.
* Qt is not needed with `--without-gui`.
* `libqrencode` is required whenever building the Qt GUI (`--with-gui`).
* ZeroMQ is enabled by default (`--enable-zmq`) and can be disabled with `--disable-zmq`.

#### Other
* librsvg is only needed if you need to run `make deploy` on (cross-compilation to) macOS.
