package=sqlite
$(package)_version=3460100
$(package)_download_path=https://sqlite.org/2024
$(package)_file_name=$(package)-autoconf-$($(package)_version).tar.gz
$(package)_sha256_hash=67d3fe6d268e6eaddcae3727fce58fcc8e9c53869bdd07a0c61e38ddf2965071

define $(package)_set_vars
$(package)_config_opts=--disable-shared --enable-static --disable-readline --disable-editline --disable-dynamic-extensions --disable-fts3 --disable-fts4 --disable-fts5 --disable-rtree --disable-session --disable-math
$(package)_config_opts_linux=--with-pic
$(package)_cflags+=-DSQLITE_DQS=0 -DSQLITE_DEFAULT_MEMSTATUS=0 -DSQLITE_OMIT_DEPRECATED -DSQLITE_OMIT_SHARED_CACHE -DSQLITE_THREADSAFE=1
endef

define $(package)_config_cmds
  $($(package)_autoconf)
endef

define $(package)_build_cmds
  $(MAKE)
endef

define $(package)_stage_cmds
  $(MAKE) DESTDIR=$($(package)_staging_dir) install
endef

define $(package)_postprocess_cmds
  rm -rf bin share lib/*.la
endef
