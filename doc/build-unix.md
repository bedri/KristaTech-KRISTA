UNIX BUILD NOTES
====================
Some notes on how to build KristaTech Core in Unix.

Note
---------------------
Always use absolute paths to configure and compile KristaTech Core and the dependencies,
For example, when specifying the path of the dependency:

	../dist/configure --enable-cxx --disable-shared --with-pic --prefix=$BDB_PREFIX

Here BDB_PREFIX must be an absolute path - it is defined using $(pwd) which ensures
the usage of the absolute path.

To Build
---------------------

```bash
./autogen.sh
./configure
make
make install # optional
```

This will build kristatech-qt as well, if the dependencies are met.

Dependencies
---------------------

These dependencies are required:

 Library     | Purpose            | Description
 ------------|--------------------|----------------------
 libboost    | Utility            | Library for threading, data structures, etc (`1.92.0` in `depends`)
 libevent    | Networking         | OS independent asynchronous networking
 libgmp      | Bignum Arithmetic  | Precision arithmetic
 blst        | BLS12-381 Crypto   | BLS12-381 signatures and pairing verification for PoBLS / KTDIP3 / LLMQ (`depends/packages/blst.mk`, `0.3.17` in `depends`, mandatory `-lblst`)

*(Note: KristaTech Core has zero OpenSSL dependency — all cryptographic operations use built-in primitives, `libsecp256k1` `v0.7.1`, and `blst` `0.3.17`.)*

Optional dependencies:

 Library     | Purpose          | Description
 ------------|------------------|----------------------
 miniupnpc   | UPnP Support     | Firewall-jumping support
 libdb4.8    | Berkeley DB      | Legacy BDB wallet storage (only needed when wallet enabled)
 libsqlite3  | SQLite3 Wallet   | Modern descriptor wallet storage (`3.46.1` static in `depends/packages/sqlite.mk`; only needed when wallet enabled)
 qt          | GUI              | GUI toolkit (Qt 6 >= 6.2.0 + `cmake`, only needed when GUI enabled)
 univalue    | Utility          | JSON parsing and encoding (bundled version will be used unless --with-system-univalue passed to configure)
 libzmq3     | ZMQ notification | Optional, allows generating ZMQ notifications (requires ZMQ version >= 4.0.0)

For the versions used, see [dependencies.md](dependencies.md)

Memory Requirements
--------------------

C++ compilers are memory-hungry. It is recommended to have at least 1.5 GB of
memory available when compiling KristaTech Core. On systems with less, gcc can be
tuned to conserve memory with additional CXXFLAGS:


    ./configure CXXFLAGS="--param ggc-min-expand=1 --param ggc-min-heapsize=32768"


## Linux Distribution Specific Instructions

### Ubuntu & Debian

#### Dependency Build Instructions

Build requirements:

    sudo apt-get install build-essential libtool bsdmainutils autotools-dev autoconf pkg-config automake python3

Now, you can either build from self-compiled [depends](/depends/README.md) (which automatically compiles `blst` 0.3.17, Boost 1.92.0, SQLite 3.46.1, Berkeley DB 4.8, and Qt 6.10.3 — zero OpenSSL required) or install the system dependencies:

    sudo apt-get install libgmp-dev libevent-dev libboost-all-dev libsqlite3-dev

KristaTech Core also requires `blst` (`libblst.a` + `blst.h`, `blst.hpp`, `blst_aux.h`) for BLS12-381 consensus crypto (mandatory `-lblst`). If not building via `depends`, install `blst` `v0.3.17` from source into `/usr/local` (matching `.github/workflows/ci.yml`):

    curl -fsSL -o v0.3.17.tar.gz "https://github.com/supranational/blst/archive/refs/tags/v0.3.17.tar.gz"
    echo "c3fef37b566b67419703b2bbb648e15176276af9a880c22aa8f5f2e8cecc2e4d  v0.3.17.tar.gz" | sha256sum -c -
    tar -xzf v0.3.17.tar.gz && cd blst-0.3.17
    CFLAGS="-O2 -fPIC -D__BLST_PORTABLE__" ./build.sh
    sudo cp libblst.a /usr/local/lib/
    sudo cp bindings/blst.h bindings/blst.hpp bindings/blst_aux.h /usr/local/include/

SQLite3 (`libsqlite3-dev`) is the default wallet backend for new wallets; BerkeleyDB is only needed for legacy BDB wallet compatibility (`-legacywallet` / migration).

To build BerkeleyDB 4.8 locally from source (preserving binary `wallet.dat` compatibility):

    ./contrib/install_db4.sh $(pwd)
    export BDB_PREFIX="$(pwd)/db4"
    ./configure BDB_LIBS="-L${BDB_PREFIX}/lib -ldb_cxx-4.8" BDB_CFLAGS="-I${BDB_PREFIX}/include"

Ubuntu and Debian have their own `libdb-dev` and `libdb++-dev` packages, but these will install
BerkeleyDB 5.1 or later. This will break binary wallet compatibility with the distributed executables, which
are based on BerkeleyDB 4.8. If you do not care about wallet compatibility,
pass `--with-incompatible-bdb` to configure (or build via `depends`).

Otherwise, you can build from self-compiled `depends` (see above).

To build KristaTech Core without wallet, see [*Disable-wallet mode*](/doc/build-unix.md#disable-wallet-mode)


Optional (see --with-miniupnpc and --enable-upnp-default):

    sudo apt-get install libminiupnpc-dev

ZMQ dependencies (provides ZMQ API):

    sudo apt-get install libzmq3-dev

GUI dependencies:

If you want to build kristatech-qt, make sure that the required packages for Qt 6 development and `cmake`
are installed. Qt 6 (`>= 6.2.0`) is required to build the GUI.
To build without GUI pass `--without-gui`.

To build with Qt 6 on Ubuntu/Debian you need the following:

    sudo apt-get install cmake qt6-base-dev qt6-base-dev-tools qt6-tools-dev qt6-tools-dev-tools qt6-l10n-tools libqt6svg6-dev libqt6charts6-dev libqrencode-dev libgl-dev libegl-dev libxkbcommon-dev libvulkan-dev

Once these are installed, they will be found by configure and a kristatech-qt executable will be
built by default.


### Fedora

#### Dependency Build Instructions

Build requirements:

    sudo dnf install which gcc-c++ libtool make cmake autoconf automake libevent-devel boost-devel libdb4-devel libdb4-cxx-devel sqlite-devel gmp-devel python3

Optional:

    sudo dnf install miniupnpc-devel zeromq-devel

To build with Qt 6 you need the following:

    sudo dnf install qt6-qttools-devel qt6-qtbase-devel qt6-qtsvg-devel qt6-qtcharts-devel qrencode-devel

Notes
-----
The release is built with GCC and then "strip kristatechd" to strip the debug
symbols, which reduces the executable size by about 90%.


miniupnpc
---------

[miniupnpc](http://miniupnp.free.fr/) may be used for UPnP port mapping.  It can be downloaded from [here](
http://miniupnp.tuxfamily.org/files/).  UPnP support is compiled in and
turned off by default.  See the configure options for upnp behavior desired:

	--without-miniupnpc      No UPnP support miniupnp not required
	--disable-upnp-default   (the default) UPnP support turned off by default at runtime
	--enable-upnp-default    UPnP support turned on by default at runtime

To build:

    tar -xzvf miniupnpc-1.6.tar.gz
    cd miniupnpc-1.6
    make
    sudo su
    make install


Berkeley DB
-----------
It is recommended to use Berkeley DB 4.8. If you have to build it yourself,
you can use [the installation script included in contrib/](/contrib/install_db4.sh)
like so:

```shell
./contrib/install_db4.sh `pwd`
```

from the root of the repository.

**Note**: You only need Berkeley DB if the wallet is enabled (see [*Disable-wallet mode*](/doc/build-unix.md#disable-wallet-mode)).

Boost
-----
If you need to build Boost yourself:

	sudo su
	./bootstrap.sh
	./b2 install


Security
--------
To help make your KristaTech Core installation more secure by making certain attacks impossible to
exploit even if a vulnerability is found, binaries are hardened by default.
This can be disabled with:

Hardening Flags:

	./configure --enable-hardening
	./configure --disable-hardening


Hardening enables the following features:
* _Position Independent Executable_: Build position independent code to take advantage of Address Space Layout Randomization
    offered by some kernels. Attackers who can cause execution of code at an arbitrary memory
    location are thwarted if they don't know where anything useful is located.
    The stack and heap are randomly located by default, but this allows the code section to be
    randomly located as well.

    On an AMD64 processor where a library was not compiled with -fPIC, this will cause an error
    such as: "relocation R_X86_64_32 against `......' can not be used when making a shared object;"

    To test that you have built PIE executable, install scanelf, part of paxutils, and use:

    	scanelf -e ./kristatechd

    The output should contain:

     TYPE
    ET_DYN

* _Non-executable Stack_: If the stack is executable then trivial stack-based buffer overflow exploits are possible if
    vulnerable buffers are found. By default, KristaTech Core should be built with a non-executable stack
    but if one of the libraries it uses asks for an executable stack or someone makes a mistake
    and uses a compiler extension which requires an executable stack, it will silently build an
    executable without the non-executable stack protection.

    To verify that the stack is non-executable after compiling use:
    `scanelf -e ./kristatechd`

    The output should contain:
	STK/REL/PTL
	RW- R-- RW-

    The STK RW- means that the stack is readable and writeable but not executable.

* **Wave 3C Hardening & ELF Verification**: Default `--enable-hardening` applies `-Wstack-protector`, `-fstack-protector-all`, `-fstack-clash-protection`, `-fcf-protection=full` (x86_64 Intel CET), `-fno-strict-overflow`, and `-D_FORTIFY_SOURCE=2` across the core daemon/Qt targets as well as `univalue`, `secp256k1`, `crypto`, and `zmq`. Verify PIE, Full RELRO, NX, and stack-protector invariants on built binaries with:
  ```bash
  make -C src check-security
  ```
  Pass `--enable-fuzz` to `./configure` to compile the LibFuzzer-compatible `src/test/fuzz_kristatech` harness.

Disable-wallet mode
--------------------
**Note:** This functionality is not yet completely implemented, and compilation using the below option will currently fail.

When the intention is to run only a P2P node without a wallet, KristaTech Core may be compiled in
disable-wallet mode with:

    ./configure --disable-wallet

In this case there is no dependency on Berkeley DB 4.8 or SQLite3.


Additional Configure Flags
--------------------------
A list of additional configure flags can be displayed with:

    ./configure --help


ARM Cross-compilation
-------------------
These steps can be performed on, for example, an Ubuntu VM. The depends system
will also work on other Linux distributions, however the commands for
installing the toolchain will be different.

Make sure you install the build requirements mentioned above.
Then, install the toolchain and curl:

    sudo apt-get install g++-arm-linux-gnueabihf curl

To build executables for ARM:

    cd depends
    make HOST=arm-linux-gnueabihf NO_QT=1
    cd ..
    ./autogen.sh
    ./configure --prefix=$PWD/depends/arm-linux-gnueabihf --enable-glibc-back-compat --enable-reduce-exports LDFLAGS=-static-libstdc++
    make


For further documentation on the depends system see [README.md](../depends/README.md) in the depends directory.
