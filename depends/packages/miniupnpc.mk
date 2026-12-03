package=miniupnpc
$(package)_version=2.3.5
$(package)_download_path=https://miniupnp.tuxfamily.org/files
$(package)_file_name=$(package)-$($(package)_version).tar.gz
$(package)_sha256_hash=b9a1e57233216c5f62572de6d628e73e910f50cdb71e9c0eb89b169ce154d256

define $(package)_set_vars
$(package)_cflags_linux=-fPIC
$(package)_build_opts=CC="$($(package)_cc)"
$(package)_build_opts_linux=build/libminiupnpc.a
$(package)_build_opts_darwin=LIBTOOL="$($(package)_libtool)" build/libminiupnpc.a
$(package)_build_opts_mingw32=-f Makefile.mingw libminiupnpc.a
$(package)_build_env+=CFLAGS="$($(package)_cflags) $($(package)_cppflags)" AR="$($(package)_ar)"
endef

define $(package)_preprocess_cmds
  mkdir -p build && \
  sed -e 's|MINIUPNPC_VERSION_STRING "version"|MINIUPNPC_VERSION_STRING "$($(package)_version)"|' -e 's|OS/version|$(host)|' miniupnpcstrings.h.in > miniupnpcstrings.h && \
  cp miniupnpcstrings.h build/miniupnpcstrings.h
endef

define $(package)_build_cmds
	$(MAKE) $($(package)_build_opts)
endef

define $(package)_stage_cmds
	mkdir -p $($(package)_staging_prefix_dir)/include/miniupnpc $($(package)_staging_prefix_dir)/lib && \
	install include/*.h $($(package)_staging_prefix_dir)/include/miniupnpc && \
	install $(if $(findstring mingw32,$(host_os)),libminiupnpc.a,build/libminiupnpc.a) $($(package)_staging_prefix_dir)/lib
endef
