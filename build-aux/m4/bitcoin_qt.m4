dnl Copyright (c) 2013-2016 The Bitcoin Core developers
dnl Copyright (c) 2026 The KristaTech Core Developers
dnl Distributed under the MIT software license, see the accompanying
dnl file COPYING or http://www.opensource.org/licenses/mit-license.php.

dnl Helper for cases where a Qt dependency is not met.
dnl Output: If Qt version is auto, set bitcoin_enable_qt to false. Else, exit.
AC_DEFUN([BITCOIN_QT_FAIL],[
  if test "x$bitcoin_qt_want_version" = xauto && test "x$bitcoin_qt_force" != xyes; then
    if test "x$bitcoin_enable_qt" != xno; then
      AC_MSG_WARN([$1; kristatech-qt frontend will not be built])
    fi
    bitcoin_enable_qt=no
    bitcoin_enable_qt_test=no
  else
    AC_MSG_ERROR([$1])
  fi
])

AC_DEFUN([BITCOIN_QT_CHECK],[
  if test "x$bitcoin_enable_qt" != xno && test "x$bitcoin_qt_want_version" != xno; then
    true
    $1
  else
    true
    $2
  fi
])

dnl BITCOIN_QT_PATH_PROGS([FOO], [foo foo2], [/path/to/search/first], [continue if missing])
dnl Helper for finding the path of programs needed for Qt.
dnl Inputs: $1: Variable to be set
dnl Inputs: $2: List of programs to search for
dnl Inputs: $3: Look for $2 here before $PATH
dnl Inputs: $4: If "yes", don't fail if $2 is not found.
dnl Output: $1 is set to the path of $2 if found. $2 are searched in order.
AC_DEFUN([BITCOIN_QT_PATH_PROGS],[
  BITCOIN_QT_CHECK([
    if test "x$3" != x; then
      AC_PATH_PROGS($1,$2,,$3)
    else
      AC_PATH_PROGS($1,$2)
    fi
    if test "x$$1" = x && test "x$4" != xyes; then
      BITCOIN_QT_FAIL([$1 not found])
    fi
  ])
])

dnl Initialize Qt input.
dnl This must be called before any other BITCOIN_QT* macros to ensure that
dnl input variables are set correctly.
dnl CAUTION: Do not use this inside of a conditional.
AC_DEFUN([BITCOIN_QT_INIT],[
  dnl enable Qt support
  AC_ARG_WITH([gui],
    [AS_HELP_STRING([--with-gui@<:@=no|qt6|auto@:>@],
    [build kristatech-qt GUI (default=auto)])],
    [
     bitcoin_qt_want_version=$withval
     if test "x$bitcoin_qt_want_version" = xyes; then
       bitcoin_qt_force=yes
       bitcoin_qt_want_version=auto
     fi
    ],
    [bitcoin_qt_want_version=auto])

  AC_ARG_WITH([qt-incdir],[AS_HELP_STRING([--with-qt-incdir=INC_DIR],[specify Qt include path (overridden by cmake)])], [qt_include_path=$withval], [])
  AC_ARG_WITH([qt-libdir],[AS_HELP_STRING([--with-qt-libdir=LIB_DIR],[specify Qt lib path (overridden by cmake)])], [qt_lib_path=$withval], [])
  AC_ARG_WITH([qt-plugindir],[AS_HELP_STRING([--with-qt-plugindir=PLUGIN_DIR],[specify Qt plugin path (overridden by cmake)])], [qt_plugin_path=$withval], [])
  AC_ARG_WITH([qt-translationdir],[AS_HELP_STRING([--with-qt-translationdir=PLUGIN_DIR],[specify Qt translation path (overridden by cmake)])], [qt_translation_path=$withval], [])
  AC_ARG_WITH([qt-svgdir],[AS_HELP_STRING([--with-qt-svgdir=PLUGIN_DIR],[specify Qt svg path (overridden by cmake)])], [qt_svg_path=$withval], [])
  AC_ARG_WITH([qt-bindir],[AS_HELP_STRING([--with-qt-bindir=BIN_DIR],[specify Qt bin path])], [qt_bin_path=$withval], [])

  AC_ARG_WITH([qtdbus],
    [AS_HELP_STRING([--with-qtdbus],
    [enable DBus support (default is yes if Qt is enabled and QtDBus is found)])],
    [use_dbus=$withval],
    [use_dbus=auto])

  AC_SUBST(QT_TRANSLATION_DIR,$qt_translation_path)
])

dnl Find the appropriate version of Qt6 libraries and includes.
dnl Inputs: $1: Whether pkg-config/cmake should be used. yes|no. Default: yes.
dnl Outputs: All QT_*, MOC/UIC/RCC/LRELEASE/LUPDATE, and CHARTS_* variables.
AC_DEFUN([BITCOIN_QT_CONFIGURE],[
  use_pkgconfig=$1

  if test "x$use_pkgconfig" = x; then
    use_pkgconfig=yes
  fi

  have_qt=no
  have_qt_test=no
  have_qt_dbus=no
  have_qtcharts=no

  if test "x$use_pkgconfig" = xyes; then
    BITCOIN_QT_CHECK([_BITCOIN_QT_FIND_LIBS_WITH_CMAKE])
  else
    BITCOIN_QT_CHECK([_BITCOIN_QT_FIND_LIBS_WITHOUT_PKGCONFIG])
  fi

  BITCOIN_QT_CHECK([
    if test "x$bitcoin_cv_qt_minimumrequired" != xyes; then
      BITCOIN_QT_FAIL([Qt6 >= 6.2.0 not found or not supported])
    fi
  ])

  BITCOIN_QT_CHECK([
    TEMP_CPPFLAGS=$CPPFLAGS
    TEMP_CXXFLAGS=$CXXFLAGS
    CPPFLAGS="$QT_INCLUDES $QT_SVG_INCLUDES $CPPFLAGS"
    CXXFLAGS="$PIC_FLAGS $CXXFLAGS"
    _BITCOIN_QT_IS_STATIC
    if test "x$bitcoin_cv_static_qt" = xyes; then
      AC_DEFINE(QT_STATICPLUGIN, 1, [Define this symbol if Qt plugins are static])
      if test "x$use_pkgconfig" != xyes; then
        _BITCOIN_QT_FIND_STATIC_PLUGINS
        _BITCOIN_QT_CHECK_STATIC_PLUGINS([Q_IMPORT_PLUGIN(QMinimalIntegrationPlugin)],[-lqminimal])
        _BITCOIN_QT_CHECK_STATIC_PLUGINS([Q_IMPORT_PLUGIN(QSvgPlugin)],[-lqsvg])
        _BITCOIN_QT_CHECK_STATIC_PLUGINS([Q_IMPORT_PLUGIN(QGifPlugin)],[-lqgif])
        _BITCOIN_QT_CHECK_STATIC_PLUGINS([Q_IMPORT_PLUGIN(QSvgIconPlugin)],[-lqsvgicon])
      else
        _BITCOIN_QT_CHECK_STATIC_PLUGINS([Q_IMPORT_PLUGIN(QMinimalIntegrationPlugin)],[])
        _BITCOIN_QT_CHECK_STATIC_PLUGINS([Q_IMPORT_PLUGIN(QSvgPlugin)],[])
        _BITCOIN_QT_CHECK_STATIC_PLUGINS([Q_IMPORT_PLUGIN(QGifPlugin)],[])
        _BITCOIN_QT_CHECK_STATIC_PLUGINS([Q_IMPORT_PLUGIN(QSvgIconPlugin)],[])
      fi
      AC_DEFINE(QT_QPA_PLATFORM_MINIMAL, 1, [Define this symbol if the minimal Qt platform exists])
      if test "x$TARGET_OS" = xwindows; then
        if test "x$use_pkgconfig" != xyes; then
          _BITCOIN_QT_CHECK_STATIC_PLUGINS([Q_IMPORT_PLUGIN(QWindowsIntegrationPlugin)],[-lqwindows])
          _BITCOIN_QT_CHECK_STATIC_PLUGINS([Q_IMPORT_PLUGIN(QWindowsVistaStylePlugin)],[-lqmodernwindowsstyle])
        else
          _BITCOIN_QT_CHECK_STATIC_PLUGINS([Q_IMPORT_PLUGIN(QWindowsIntegrationPlugin)],[])
        fi
        AC_DEFINE(QT_QPA_PLATFORM_WINDOWS, 1, [Define this symbol if the Qt platform is Windows])
      elif test "x$TARGET_OS" = xlinux; then
        if test "x$use_pkgconfig" != xyes; then
          _BITCOIN_QT_CHECK_STATIC_PLUGINS([Q_IMPORT_PLUGIN(QXcbIntegrationPlugin)],[-lqxcb])
        else
          _BITCOIN_QT_CHECK_STATIC_PLUGINS([Q_IMPORT_PLUGIN(QXcbIntegrationPlugin)],[])
        fi
        AC_DEFINE(QT_QPA_PLATFORM_XCB, 1, [Define this symbol if the Qt platform is XCB])
      elif test "x$TARGET_OS" = xdarwin; then
        AX_CHECK_LINK_FLAG([[-framework IOKit]],[QT_LIBS="$QT_LIBS -framework IOKit"],[AC_MSG_ERROR(could not iokit framework)])
        if test "x$use_pkgconfig" != xyes; then
          _BITCOIN_QT_CHECK_STATIC_PLUGINS([Q_IMPORT_PLUGIN(QCocoaIntegrationPlugin)],[-lqcocoa])
        else
          _BITCOIN_QT_CHECK_STATIC_PLUGINS([Q_IMPORT_PLUGIN(QCocoaIntegrationPlugin)],[])
        fi
        AC_DEFINE(QT_QPA_PLATFORM_COCOA, 1, [Define this symbol if the Qt platform is Cocoa])
      fi
    fi
    CPPFLAGS=$TEMP_CPPFLAGS
    CXXFLAGS=$TEMP_CXXFLAGS
  ])

  if test "x$use_hardening" != xno; then
    BITCOIN_QT_CHECK([
    AC_MSG_CHECKING([whether -fPIE can be used with this Qt config])
    TEMP_CPPFLAGS=$CPPFLAGS
    TEMP_CXXFLAGS=$CXXFLAGS
    CPPFLAGS="$QT_INCLUDES $CPPFLAGS"
    CXXFLAGS="$PIE_FLAGS $CXXFLAGS"
    AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
        #include <QtCore/qconfig.h>
        #ifndef QT_VERSION
        #  include <QtCore/qglobal.h>
        #endif
      ]],
      [[
        #if defined(QT_REDUCE_RELOCATIONS)
        choke
        #endif
      ]])],
      [ AC_MSG_RESULT(yes); QT_PIE_FLAGS=$PIE_FLAGS ],
      [ AC_MSG_RESULT(no); QT_PIE_FLAGS=$PIC_FLAGS]
    )
    CPPFLAGS=$TEMP_CPPFLAGS
    CXXFLAGS=$TEMP_CXXFLAGS
    ])
  else
    BITCOIN_QT_CHECK([
    AC_MSG_CHECKING([whether -fPIC is needed with this Qt config])
    TEMP_CPPFLAGS=$CPPFLAGS
    CPPFLAGS="$QT_INCLUDES $CPPFLAGS"
    AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
        #include <QtCore/qconfig.h>
        #ifndef QT_VERSION
        #  include <QtCore/qglobal.h>
        #endif
      ]],
      [[
        #if defined(QT_REDUCE_RELOCATIONS)
        choke
        #endif
      ]])],
      [ AC_MSG_RESULT(no)],
      [ AC_MSG_RESULT(yes); QT_PIE_FLAGS=$PIC_FLAGS]
    )
    CPPFLAGS=$TEMP_CPPFLAGS
    ])
  fi

  if test "x$qt_bin_path" = x && test "x$QT6_PREFIX" != x; then
    qt_bin_path="$QT6_PREFIX/libexec:$QT6_PREFIX/bin"
  fi
  if test "x$qt_bin_path" = x; then
    qt_bin_path="/usr/lib/qt6/libexec:/usr/lib/x86_64-linux-gnu/qt6/libexec:/usr/libexec/qt6"
  fi

  if test "x$MOC" = x; then
    BITCOIN_QT_PATH_PROGS([MOC], [moc-qt6 moc6 moc], $qt_bin_path)
  fi
  if test "x$UIC" = x; then
    BITCOIN_QT_PATH_PROGS([UIC], [uic-qt6 uic6 uic], $qt_bin_path)
  fi
  if test "x$RCC" = x; then
    BITCOIN_QT_PATH_PROGS([RCC], [rcc-qt6 rcc6 rcc], $qt_bin_path)
  fi
  if test "x$LRELEASE" = x; then
    BITCOIN_QT_PATH_PROGS([LRELEASE], [lrelease-qt6 lrelease6 lrelease], $qt_bin_path)
  fi
  if test "x$LUPDATE" = x; then
    BITCOIN_QT_PATH_PROGS([LUPDATE], [lupdate-qt6 lupdate6 lupdate], $qt_bin_path, yes)
  fi

  MOC_DEFS='-DHAVE_CONFIG_H -I$(srcdir)'
  case $host in
    *darwin*)
     BITCOIN_QT_CHECK([
       MOC_DEFS="${MOC_DEFS} -DQ_OS_MAC"
       base_frameworks="-framework Foundation -framework ApplicationServices -framework AppKit"
       AX_CHECK_LINK_FLAG([[$base_frameworks]],[QT_LIBS="$QT_LIBS $base_frameworks"],[AC_MSG_ERROR([could not find base frameworks])])
     ])
    ;;
    *mingw*)
       BITCOIN_QT_CHECK([
         AX_CHECK_LINK_FLAG([[-mwindows]],[QT_LDFLAGS="$QT_LDFLAGS -mwindows"],[AC_MSG_WARN([-mwindows linker support not detected])])
       ])
  esac

  dnl enable Qt support
  AC_MSG_CHECKING([whether to build ]AC_PACKAGE_NAME[ GUI])
  BITCOIN_QT_CHECK([
    bitcoin_enable_qt=yes
    bitcoin_enable_qt_test=yes
    if test "x$have_qt_test" = xno; then
      bitcoin_enable_qt_test=no
    fi
    bitcoin_enable_qt_dbus=no
    if test "x$use_dbus" != xno && test "x$have_qt_dbus" = xyes; then
      bitcoin_enable_qt_dbus=yes
    fi
    if test "x$use_dbus" = xyes && test "x$have_qt_dbus" = xno; then
      AC_MSG_ERROR([libQt6DBus not found. Install libQt6DBus or remove --with-qtdbus.])
    fi
    if test "x$LUPDATE" = x; then
      AC_MSG_WARN([lupdate is required to update Qt translations])
    fi
  ],[
    bitcoin_enable_qt=no
  ])
  AC_MSG_RESULT([$bitcoin_enable_qt (Qt6)])

  AC_SUBST(QT_PIE_FLAGS)
  AC_SUBST(QT_INCLUDES)
  AC_SUBST(QT_LIBS)
  AC_SUBST(QT_LDFLAGS)
  AC_SUBST(QT_SVG_INCLUDES)
  AC_SUBST(QT_SVG_LIBS)
  AC_SUBST(QT_DBUS_INCLUDES)
  AC_SUBST(QT_DBUS_LIBS)
  AC_SUBST(QT_TEST_INCLUDES)
  AC_SUBST(QT_TEST_LIBS)
  AC_SUBST(QT_SELECT, qt6)
  AC_SUBST(MOC_DEFS)
])

dnl Internal. Discover Qt6 headers, libraries, static plugins, and tools via CMake.
AC_DEFUN([_BITCOIN_QT_FIND_LIBS_WITH_CMAKE],[
  AC_PATH_PROG([CMAKE], [cmake])
  if test "x$CMAKE" = x; then
    BITCOIN_QT_FAIL([cmake not found (required for Qt6 configuration)])
  else
    AC_MSG_CHECKING([for Qt6 >= 6.2.0 via cmake])
    rm -rf conftest_qt6 && mkdir -p conftest_qt6
    cat > conftest_qt6/main.cpp <<'EOF'
int main() { return 0; }
EOF
    cat > conftest_qt6/CMakeLists.txt <<'EOF'
cmake_minimum_required(VERSION 3.16)
project(qt6_probe LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
find_package(Qt6 6.2.0 QUIET COMPONENTS Core Gui Widgets Network Svg Concurrent
    OPTIONAL_COMPONENTS DBus Test Charts LinguistTools)
if(NOT Qt6Core_FOUND OR NOT Qt6Gui_FOUND OR NOT Qt6Widgets_FOUND OR NOT Qt6Network_FOUND OR NOT Qt6Svg_FOUND OR NOT Qt6Concurrent_FOUND)
  file(WRITE "${CMAKE_BINARY_DIR}/qt6_info.sh" "qt6_probe_ok=no\n")
  return()
endif()
get_target_property(_qt6_core_type Qt6::Core TYPE)
file(WRITE "${CMAKE_BINARY_DIR}/qt6_info.sh"
  "qt6_probe_ok=yes\n"
  "qt6_version=\"${Qt6_VERSION}\"\n"
  "qt6_core_type=\"${_qt6_core_type}\"\n"
  "have_qt_dbus_cmake=\"${Qt6DBus_FOUND}\"\n"
  "have_qt_test_cmake=\"${Qt6Test_FOUND}\"\n"
  "have_qt_charts_cmake=\"${Qt6Charts_FOUND}\"\n"
)
foreach(_tool moc uic rcc lrelease lupdate)
  if(TARGET Qt6::${_tool})
    file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/tool_${_tool}.txt" CONTENT "$<TARGET_FILE:Qt6::${_tool}>")
  endif()
endforeach()
add_executable(probe_base main.cpp)
target_link_libraries(probe_base PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Svg Qt6::Concurrent)
if(_qt6_core_type STREQUAL "STATIC_LIBRARY")
  foreach(_plug QMinimalIntegrationPlugin QXcbIntegrationPlugin QWindowsIntegrationPlugin QCocoaIntegrationPlugin QSvgPlugin QSvgIconPlugin QGifPlugin)
    if(TARGET Qt6::${_plug})
      target_link_libraries(probe_base PRIVATE Qt6::${_plug})
    endif()
  endforeach()
endif()
if(Qt6DBus_FOUND)
  add_executable(probe_dbus main.cpp)
  target_link_libraries(probe_dbus PRIVATE Qt6::DBus)
endif()
if(Qt6Test_FOUND)
  add_executable(probe_test main.cpp)
  target_link_libraries(probe_test PRIVATE Qt6::Test)
endif()
if(Qt6Charts_FOUND)
  add_executable(probe_charts main.cpp)
  target_link_libraries(probe_charts PRIVATE Qt6::Charts)
endif()
EOF
    qt6_cmake_args="-DCMAKE_BUILD_TYPE=Release -DCMAKE_SKIP_RPATH=TRUE"
    if test "x$Qt6_DIR" != x; then
      qt6_cmake_args="$qt6_cmake_args -DQt6_DIR=$Qt6_DIR"
    fi
    qt6_prefix_list="$QT6_PREFIX"
    if test "x$qt_lib_path" != x; then
      qt6_prefix_list="$qt_lib_path:$qt_lib_path/..:$qt6_prefix_list"
    fi
    if test "x$qt_include_path" != x; then
      qt6_prefix_list="$qt_include_path:$qt_include_path/..:$qt6_prefix_list"
    fi
    if test "x$qt6_prefix_list" != x; then
      qt6_cmake_args="$qt6_cmake_args -DCMAKE_PREFIX_PATH=$qt6_prefix_list"
    fi

    if env -u CC -u CXX "$CMAKE" -S conftest_qt6 -B conftest_qt6/build -G "Unix Makefiles" $qt6_cmake_args >conftest_qt6/cmake.log 2>&1; then
      . ./conftest_qt6/build/qt6_info.sh
    else
      qt6_probe_ok=no
    fi

    if test "x$qt6_probe_ok" = xyes; then
      AC_MSG_RESULT([yes ($qt6_version, $qt6_core_type)])
      have_qt=yes
      bitcoin_cv_qt_minimumrequired=yes

      qt6_extract_cflags() {
        sed -n -e 's/^CXX_DEFINES = //p' -e 's/^CXX_INCLUDES = //p' "[$]1" | tr '\n' ' ' | sed -e 's/-DQT_NO_DEBUG//g' -e 's/-DQT_TESTCASE_@<:@^ @:>@*//g' -e 's/-isystem /-I/g'
      }
      qt6_normalize_libtool_libs() {
        while IFS= read -r _tok; do
          case "$_tok" in
            */lib*.so|*/lib*.so.*)
              _dir=`dirname "$_tok"`
              _file=`basename "$_tok"`
              _base="${_tok%%.so*}.so"
              if test -e "$_base"; then
                _lib="${_file#lib}"
                _lib="${_lib%%.so*}"
                printf '%s %s ' "-L$_dir" "-l$_lib"
              else
                printf '%s %s ' "-L$_dir" "-l:$_file"
              fi
              ;;
            *)
              printf '%s ' "$_tok"
              ;;
          esac
        done
      }
      qt6_extract_libs_with_objs() {
        sed -e 's/^.* -o probe_@<:@^ @:>@* *//' "[$]1" | tr ' ' '\n' | grep -v '^$' | qt6_normalize_libtool_libs
      }
      qt6_extract_libs_only() {
        sed -e 's/^.* -o probe_@<:@^ @:>@* *//' "[$]1" | tr ' ' '\n' | grep -v '^$' | grep -v '\.o$' | qt6_normalize_libtool_libs
      }

      QT_INCLUDES=`qt6_extract_cflags conftest_qt6/build/CMakeFiles/probe_base.dir/flags.make`
      QT_LIBS=`qt6_extract_libs_with_objs conftest_qt6/build/CMakeFiles/probe_base.dir/link.txt`
      QT_SVG_INCLUDES=""
      QT_SVG_LIBS=""

      if test "x$have_qt_dbus_cmake" = x1 || test "x$have_qt_dbus_cmake" = xTRUE; then
        have_qt_dbus=yes
        QT_DBUS_INCLUDES=`qt6_extract_cflags conftest_qt6/build/CMakeFiles/probe_dbus.dir/flags.make`
        QT_DBUS_LIBS=`qt6_extract_libs_only conftest_qt6/build/CMakeFiles/probe_dbus.dir/link.txt`
      fi
      if test "x$have_qt_test_cmake" = x1 || test "x$have_qt_test_cmake" = xTRUE; then
        have_qt_test=yes
        QT_TEST_INCLUDES=`qt6_extract_cflags conftest_qt6/build/CMakeFiles/probe_test.dir/flags.make`
        QT_TEST_LIBS=`qt6_extract_libs_only conftest_qt6/build/CMakeFiles/probe_test.dir/link.txt`
      fi
      if test "x$have_qt_charts_cmake" = x1 || test "x$have_qt_charts_cmake" = xTRUE; then
        have_qtcharts=yes
        CHARTS_CFLAGS=`qt6_extract_cflags conftest_qt6/build/CMakeFiles/probe_charts.dir/flags.make`
        CHARTS_LIBS=`qt6_extract_libs_only conftest_qt6/build/CMakeFiles/probe_charts.dir/link.txt`
      fi

      if test "x$qt_bin_path" = x; then
        if test -s conftest_qt6/build/tool_moc.txt; then
          MOC=`cat conftest_qt6/build/tool_moc.txt`
          qt_bin_path=`dirname "$MOC"`
        fi
        if test -s conftest_qt6/build/tool_uic.txt; then UIC=`cat conftest_qt6/build/tool_uic.txt`; fi
        if test -s conftest_qt6/build/tool_rcc.txt; then RCC=`cat conftest_qt6/build/tool_rcc.txt`; fi
        if test -s conftest_qt6/build/tool_lrelease.txt; then LRELEASE=`cat conftest_qt6/build/tool_lrelease.txt`; fi
        if test -s conftest_qt6/build/tool_lupdate.txt; then LUPDATE=`cat conftest_qt6/build/tool_lupdate.txt`; fi
      fi
    else
      AC_MSG_RESULT([no])
      bitcoin_cv_qt_minimumrequired=no
      if test -f conftest_qt6/cmake.log; then
        AS_ECHO(["$(tail -n 20 conftest_qt6/cmake.log)"]) >&AS_MESSAGE_LOG_FD
      fi
      BITCOIN_QT_FAIL([Qt6 >= 6.2.0 dependencies not found])
    fi
    rm -rf conftest_qt6
  fi
])

dnl All macros below are internal and should _not_ be used from the main
dnl configure.ac.
dnl ----

dnl Internal. Check the included version of Qt against the passed minimum one.
dnl _BITCOIN_QT_VERSIONCHECK_PROGRAM([VERSION-MAJOR-NUMBER], [VERSION-MINOR-NUMBER], [VERSION-PATCH-NUMBER])
dnl Requires: INCLUDES must be populated as necessary.
m4_define([_BITCOIN_QT_VERSIONCHECK_PROGRAM],[
  AC_LANG_PROGRAM([[
    #include <QtGlobal>
  ]],[[
    #if (QT_VERSION < QT_VERSION_CHECK($1, $2, $3))
    choke
    #endif
  ]])
])

dnl Internal. Check included version of Qt against minimum 6.2.0
dnl Requires: INCLUDES must be populated as necessary.
dnl Output: bitcoin_cv_qt_minimumrequired=yes|no
AC_DEFUN([_BITCOIN_QT_CHECK_MINIMUM_REQUIRED],[
  AC_CACHE_CHECK([for Qt >= 6.2.0], bitcoin_cv_qt_minimumrequired,[
  AC_COMPILE_IFELSE([_BITCOIN_QT_VERSIONCHECK_PROGRAM(6,2,0)],
    [bitcoin_cv_qt_minimumrequired=yes],
    [bitcoin_cv_qt_minimumrequired=no])
])])

dnl Internal. Check if the linked version of Qt was built as static libs.
dnl Requires: Qt6.
dnl Requires: INCLUDES and LIBS must be populated as necessary.
dnl Output: bitcoin_cv_static_qt=yes|no
AC_DEFUN([_BITCOIN_QT_IS_STATIC],[
  AC_CACHE_CHECK([for static Qt], bitcoin_cv_static_qt,[
    AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
        #include <QtCore/qconfig.h>
        #ifndef QT_VERSION
        #  include <QtCore/qglobal.h>
        #endif
      ]],
      [[
        #if !defined(QT_STATIC)
        choke
        #endif
      ]])],
      [bitcoin_cv_static_qt=yes],
      [bitcoin_cv_static_qt=no])
    ])
])

dnl Internal. Check if the link-requirements for static plugins are met.
dnl Requires: INCLUDES and LIBS must be populated as necessary.
dnl Inputs: $1: A series of Q_IMPORT_PLUGIN().
dnl Inputs: $2: Extra libraries that resolve $1 (if not already in QT_LIBS).
dnl Output: QT_LIBS is prepended or configure exits.
AC_DEFUN([_BITCOIN_QT_CHECK_STATIC_PLUGINS],[
  AC_MSG_CHECKING([for static Qt plugin link: $1])
  CHECK_STATIC_PLUGINS_TEMP_LIBS="$LIBS"
  LIBS="$2 $QT_LIBS $LIBS"
  AC_LINK_IFELSE([AC_LANG_PROGRAM([[
    #define QT_STATICPLUGIN
    #include <QtPlugin>
    $1]],
    [[return 0;]])],
    [AC_MSG_RESULT([yes]); if test "x$2" != x; then QT_LIBS="$2 $QT_LIBS"; fi],
    [AC_MSG_RESULT([no]); BITCOIN_QT_FAIL([Could not resolve: $1])])
  LIBS="$CHECK_STATIC_PLUGINS_TEMP_LIBS"
])

dnl Internal. Find paths necessary for linking Qt static plugins (without pkg-config fallback)
AC_DEFUN([_BITCOIN_QT_FIND_STATIC_PLUGINS],[
    if test "x$qt_plugin_path" != x; then
      QT_LIBS="$QT_LIBS -L$qt_plugin_path/platforms -L$qt_plugin_path/imageformats -L$qt_plugin_path/iconengines"
      if test -d "$qt_plugin_path/accessible"; then
        QT_LIBS="$QT_LIBS -L$qt_plugin_path/accessible"
      fi
      if test -d "$qt_plugin_path/styles"; then
        QT_LIBS="$QT_LIBS -L$qt_plugin_path/styles"
      fi
    fi
])

dnl Internal. Find Qt6 libraries without using pkg-config or cmake (--without-pkg-config fallback).
AC_DEFUN([_BITCOIN_QT_FIND_LIBS_WITHOUT_PKGCONFIG],[
  TEMP_CPPFLAGS="$CPPFLAGS"
  TEMP_CXXFLAGS="$CXXFLAGS"
  CXXFLAGS="$PIC_FLAGS $CXXFLAGS"
  TEMP_LIBS="$LIBS"
  BITCOIN_QT_CHECK([
    if test "x$qt_include_path" != x; then
      QT_INCLUDES="-I$qt_include_path -I$qt_include_path/QtCore -I$qt_include_path/QtGui -I$qt_include_path/QtWidgets -I$qt_include_path/QtNetwork -I$qt_include_path/QtTest -I$qt_include_path/QtDBus -I$qt_include_path/QtConcurrent -I$qt_include_path/QtSvg -I$qt_include_path/QtCharts"
      CPPFLAGS="$QT_INCLUDES $CPPFLAGS"
    fi
  ])

  BITCOIN_QT_CHECK([AC_CHECK_HEADER([QtPlugin],,BITCOIN_QT_FAIL([Qt6Core headers missing]))])
  BITCOIN_QT_CHECK([AC_CHECK_HEADER([QApplication],, BITCOIN_QT_FAIL([Qt6Gui headers missing]))])
  BITCOIN_QT_CHECK([AC_CHECK_HEADER([QLocalSocket],, BITCOIN_QT_FAIL([Qt6Network headers missing]))])
  BITCOIN_QT_CHECK([AC_CHECK_HEADER([QtConcurrent],, BITCOIN_QT_FAIL([Qt6Concurrent headers missing]))])

  BITCOIN_QT_CHECK([
    _BITCOIN_QT_CHECK_MINIMUM_REQUIRED
    QT_LIB_PREFIX=Qt6
  ])

  BITCOIN_QT_CHECK([
    LIBS=
    if test "x$qt_lib_path" != x; then
      LIBS="$LIBS -L$qt_lib_path"
    fi
    if test "x$TARGET_OS" = xwindows; then
      AC_CHECK_LIB([imm32], [main],, BITCOIN_QT_FAIL([libimm32 not found]))
    fi
  ])

  BITCOIN_QT_CHECK(AC_CHECK_LIB([z], [main],,AC_MSG_WARN([zlib not found. Assuming Qt has it built-in])))
  BITCOIN_QT_CHECK(AC_CHECK_LIB([${QT_LIB_PREFIX}Core],       [main],,BITCOIN_QT_FAIL(lib${QT_LIB_PREFIX}Core not found)))
  BITCOIN_QT_CHECK(AC_CHECK_LIB([${QT_LIB_PREFIX}Gui],        [main],,BITCOIN_QT_FAIL(lib${QT_LIB_PREFIX}Gui not found)))
  BITCOIN_QT_CHECK(AC_CHECK_LIB([${QT_LIB_PREFIX}Network],    [main],,BITCOIN_QT_FAIL(lib${QT_LIB_PREFIX}Network not found)))
  BITCOIN_QT_CHECK(AC_CHECK_LIB([${QT_LIB_PREFIX}Widgets],    [main],,BITCOIN_QT_FAIL(lib${QT_LIB_PREFIX}Widgets not found)))
  BITCOIN_QT_CHECK(AC_CHECK_LIB([${QT_LIB_PREFIX}Concurrent], [main],,BITCOIN_QT_FAIL(lib${QT_LIB_PREFIX}Concurrent not found)))
  QT_LIBS="$LIBS"
  LIBS="$TEMP_LIBS"

  BITCOIN_QT_CHECK([
    LIBS=
    if test "x$qt_lib_path" != x; then
      LIBS="-L$qt_lib_path"
    fi
    AC_CHECK_LIB([${QT_LIB_PREFIX}Svg], [main],, BITCOIN_QT_FAIL(lib${QT_LIB_PREFIX}Svg not found))
    AC_CHECK_HEADER([QtSvg],, BITCOIN_QT_FAIL(lib${QT_LIB_PREFIX}Svg not found))
    QT_LIBS="$LIBS $QT_LIBS"
    QT_SVG_LIBS="$LIBS"
    LIBS=
    if test "x$qt_lib_path" != x; then
      LIBS="-L$qt_lib_path"
    fi
    AC_CHECK_LIB([${QT_LIB_PREFIX}Test], [main],, have_qt_test=no)
    AC_CHECK_HEADER([QTest],, have_qt_test=no)
    QT_TEST_LIBS="$LIBS"
    if test "x$use_dbus" != xno; then
      LIBS=
      if test "x$qt_lib_path" != x; then
        LIBS="-L$qt_lib_path"
      fi
      AC_CHECK_LIB([${QT_LIB_PREFIX}DBus], [main],, have_qt_dbus=no)
      AC_CHECK_HEADER([QtDBus],, have_qt_dbus=no)
      QT_DBUS_LIBS="$LIBS"
    fi
  ])
  CPPFLAGS="$TEMP_CPPFLAGS"
  CXXFLAGS="$TEMP_CXXFLAGS"
  LIBS="$TEMP_LIBS"
])
