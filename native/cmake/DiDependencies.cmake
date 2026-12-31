include_guard(GLOBAL)
# 依存はこのファイルだけで宣言する。版はすべて URL_HASH / commit で固定。
# 取得済みのものを使うときは -DFETCHCONTENT_SOURCE_DIR_<NAME>=<展開先> を渡す (BOOST / JSON / SQLITE)。

find_package(OpenSSL 3 REQUIRED)
find_package(Threads REQUIRED)

# nlohmann_json 3.11.3
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install OFF CACHE BOOL "" FORCE)
FetchContent_Declare(json URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
  URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d)

# Boost 1.87.0 (Asio / Beast のヘッダだけを使う。SOURCE_SUBDIR に存在しない名前を渡し、ビルドさせない)
FetchContent_Declare(boost URL https://github.com/boostorg/boost/releases/download/boost-1.87.0/boost-1.87.0-b2-nodocs.zip
  URL_HASH SHA256=40efbb1f38b8cf186fd7bb12809f561ae1c233bae0f75146862e9bfce77d0d42
  SOURCE_SUBDIR discutere-header-only)

# SQLite 3.53.4: better-sqlite3 13.0.3 が同梱・コンパイルしている amalgamation と同一物 (移行前と同じ実体)。
# tarball 全体のハッシュで固定する。sqlite3.c 単体の SHA256 は
# 6a2805f8c1ef020a7086e62258519323cf98b219e9fe87a42065d916cfebaefc。
FetchContent_Declare(sqlite URL https://registry.npmjs.org/better-sqlite3/-/better-sqlite3-13.0.3.tgz
  URL_HASH SHA256=77e0513dc1a469fb3bceec4c7fb5ad3f403109787eda05be047ec17fd56868cb
  SOURCE_SUBDIR discutere-no-build)

# Lorica: リポの submodule (lib/lorica、commit は gitlink で固定) を使う。別の checkout を使うときは
# -DLORICA_SOURCE_DIR=<path>。
set(LORICA_SOURCE_DIR "" CACHE PATH "Lorica checkout (empty = the lib/lorica submodule)")
set(LORICA_BUILD_PROTECTION OFF CACHE BOOL "" FORCE)
set(LORICA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
if(LORICA_SOURCE_DIR)
  set(_di_lorica_dir ${LORICA_SOURCE_DIR})
else()
  get_filename_component(_di_lorica_dir ${CMAKE_CURRENT_LIST_DIR}/../../lib/lorica ABSOLUTE)
endif()
if(NOT EXISTS ${_di_lorica_dir}/CMakeLists.txt)
  message(FATAL_ERROR "Lorica が ${_di_lorica_dir} に無い。git submodule update --init lib/lorica を実行するか、"
    "-DLORICA_SOURCE_DIR=<checkout> を渡す")
endif()
# 固定する commit (LUDIARS の C++ 各リポで共通、job cpp-lorica-20261111)。gitlink もこの値。
# checkout が git の作業ツリーなら HEAD を照合し、違えば止める (別の commit を試すときだけ
# -DDI_LORICA_ALLOW_OTHER_COMMIT=ON)。git でない展開物 (tarball 等) は照合できないので照合しない。
set(DI_LORICA_COMMIT 5e8281b0e60fa16f814e16eaa620715937e8618d)
option(DI_LORICA_ALLOW_OTHER_COMMIT "Allow a Lorica checkout whose HEAD differs from DI_LORICA_COMMIT" OFF)
find_package(Git QUIET)
if(GIT_FOUND AND EXISTS ${_di_lorica_dir}/.git)
  execute_process(COMMAND ${GIT_EXECUTABLE} -C ${_di_lorica_dir} rev-parse HEAD
    OUTPUT_VARIABLE _di_lorica_head OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE _di_lorica_rc)
  if(_di_lorica_rc EQUAL 0 AND NOT _di_lorica_head STREQUAL DI_LORICA_COMMIT)
    if(DI_LORICA_ALLOW_OTHER_COMMIT)
      message(WARNING "Lorica ${_di_lorica_dir} は ${_di_lorica_head} (固定は ${DI_LORICA_COMMIT})")
    else()
      message(FATAL_ERROR "Lorica ${_di_lorica_dir} は ${_di_lorica_head} で、固定の ${DI_LORICA_COMMIT} と違う。"
        "git submodule update --init lib/lorica を実行する (別の commit を試すなら -DDI_LORICA_ALLOW_OTHER_COMMIT=ON)")
    endif()
  endif()
endif()
add_subdirectory(${_di_lorica_dir} ${CMAKE_BINARY_DIR}/_lorica EXCLUDE_FROM_ALL)
# tests/lorica_applied が Lorica の tools/verify_binary.py を探すのに使う。
set(DI_LORICA_DIR ${_di_lorica_dir})

# PDFium 161.0.8218 (Chromium の PDF 部品、BSD-3-Clause / Apache-2.0)。NuGet の bblanchon.PDFium.* に入っている
# ビルド済みの共有ライブラリを使う。使うのは仕様書の抽出 (sidecar/spec_extract) だけで、常駐サーバはリンクしない。
if(WIN32)
  set(_di_pdfium_package win32)
  set(_di_pdfium_sha256 70204afea33724dc1286827a79da5de6f8f4c4b02d0df00efb5d5ce5c25f1784)
else()
  set(_di_pdfium_package linux)
  set(_di_pdfium_sha256 78734d655ec2e407620935b70ec0922b7bea0a48b903738531b9ae4d7343e888)
endif()
FetchContent_Declare(pdfium
  URL https://api.nuget.org/v3-flatcontainer/bblanchon.pdfium.${_di_pdfium_package}/161.0.8218/bblanchon.pdfium.${_di_pdfium_package}.161.0.8218.nupkg
  DOWNLOAD_NAME pdfium-${_di_pdfium_package}.zip
  URL_HASH SHA256=${_di_pdfium_sha256}
  SOURCE_SUBDIR discutere-no-build)

FetchContent_MakeAvailable(json boost sqlite pdfium)

if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
  set(_di_pdfium_arch arm64)
else()
  set(_di_pdfium_arch x64)
endif()
add_library(di_pdfium SHARED IMPORTED)
target_include_directories(di_pdfium SYSTEM INTERFACE ${pdfium_SOURCE_DIR}/build/native/include/pdfium)
if(WIN32)
  set_target_properties(di_pdfium PROPERTIES
    IMPORTED_LOCATION ${pdfium_SOURCE_DIR}/runtimes/win-${_di_pdfium_arch}/native/pdfium.dll
    IMPORTED_IMPLIB ${pdfium_SOURCE_DIR}/build/native/lib/win-${_di_pdfium_arch}/pdfium.dll.lib)
else()
  set_target_properties(di_pdfium PROPERTIES
    IMPORTED_LOCATION ${pdfium_SOURCE_DIR}/runtimes/linux-${_di_pdfium_arch}/native/libpdfium.so)
endif()

# Reuse the one-shot launch boundary and the dependency targets above.
set(_di_lapilli_dir "${CMAKE_CURRENT_LIST_DIR}/../../lib/lapilli/native")
if(NOT EXISTS "${_di_lapilli_dir}/CMakeLists.txt")
  message(FATAL_ERROR "Lapilli native is missing. Run git submodule update --init lib/lapilli")
endif()
set(LAPILLI_NATIVE_CRYPTO OFF)
set(LAPILLI_NATIVE_NET OFF)
set(LAPILLI_NATIVE_TESTS OFF)
add_subdirectory("${_di_lapilli_dir}" "${CMAKE_BINARY_DIR}/_lapilli" EXCLUDE_FROM_ALL)

# Canalis C++ 版 (lib/canalis/native、submodule の gitlink で固定)。Notion リンクの取得 (flow/notion_canalis) が
# canalis::crawl を直接リンクする。json / boost / Lorica::boundary は上で宣言したものを使う。Boost.Beast の
# 分離コンパイル単位は di_infra (beast_src.cpp) が持つので、Canalis では作らない (二重のリンクを避ける)。
# そのため Canalis の実行ファイル canalis はこのツリーでは作らない。運用スクリプトは Canalis の Release の
# 実行ファイルを env CANALIS_BIN (無ければ PATH の canalis) で呼ぶ (src/crawler/canalis-cli.ts)。
set(_di_canalis_dir "${CMAKE_CURRENT_LIST_DIR}/../../lib/canalis/native")
if(NOT EXISTS "${_di_canalis_dir}/CMakeLists.txt")
  message(FATAL_ERROR "Canalis native is missing. Run git submodule update --init lib/canalis")
endif()
set(CANALIS_COMPILE_BEAST OFF CACHE BOOL "" FORCE)
add_subdirectory("${_di_canalis_dir}" "${CMAKE_BINARY_DIR}/_canalis" EXCLUDE_FROM_ALL)

add_library(di_boost INTERFACE)
target_include_directories(di_boost SYSTEM INTERFACE ${boost_SOURCE_DIR})
# Beast は分離コンパイル: 実装 (.ipp、zlib を含む) は生成した 1 単位 (beast_src.cpp) にだけ置き、
# Discutere の翻訳単位からは宣言だけを見る。Praesidium の静的解析が Boost 内部の実装を
# Discutere のコードとして検査して失敗にしないため (自分のコードの検査は全部残る)。
target_compile_definitions(di_boost INTERFACE BOOST_ERROR_CODE_HEADER_ONLY BOOST_ASIO_NO_DEPRECATED
  BOOST_BEAST_USE_STD_STRING_VIEW BOOST_BEAST_SEPARATE_COMPILATION)
file(WRITE ${CMAKE_BINARY_DIR}/generated/beast_src.cpp "// Generated by DiDependencies.cmake. Do not edit.
#include <boost/beast/src.hpp>
")
if(WIN32)
  target_link_libraries(di_boost INTERFACE ws2_32 mswsock)
endif()

# SQLite は better-sqlite3 の deps/download.sh と同じコンパイル定義で静的ライブラリにする。
add_library(di_sqlite STATIC ${sqlite_SOURCE_DIR}/deps/sqlite3/sqlite3.c)
target_include_directories(di_sqlite SYSTEM PUBLIC ${sqlite_SOURCE_DIR}/deps/sqlite3)
target_compile_definitions(di_sqlite PRIVATE
  HAVE_INT16_T=1 HAVE_INT32_T=1 HAVE_INT8_T=1 HAVE_STDINT_H=1 HAVE_UINT16_T=1 HAVE_UINT32_T=1 HAVE_UINT8_T=1
  SQLITE_DEFAULT_CACHE_SIZE=-16000 SQLITE_DEFAULT_FOREIGN_KEYS=1 SQLITE_DEFAULT_MEMSTATUS=0
  SQLITE_DEFAULT_WAL_SYNCHRONOUS=1 SQLITE_DQS=0 SQLITE_ENABLE_COLUMN_METADATA SQLITE_ENABLE_DBSTAT_VTAB
  SQLITE_ENABLE_DESERIALIZE SQLITE_ENABLE_FTS3 SQLITE_ENABLE_FTS3_PARENTHESIS SQLITE_ENABLE_FTS4
  SQLITE_ENABLE_FTS5 SQLITE_ENABLE_GEOPOLY SQLITE_ENABLE_JSON1 SQLITE_ENABLE_MATH_FUNCTIONS
  SQLITE_ENABLE_PERCENTILE SQLITE_ENABLE_RTREE SQLITE_ENABLE_STAT4 SQLITE_ENABLE_UPDATE_DELETE_LIMIT
  SQLITE_LIKE_DOESNT_MATCH_BLOBS SQLITE_OMIT_DEPRECATED SQLITE_OMIT_PROGRESS_CALLBACK SQLITE_OMIT_SHARED_CACHE
  SQLITE_OMIT_TCL_VARIABLE SQLITE_SOUNDEX SQLITE_THREADSAFE=2 SQLITE_TRACE_SIZE_LIMIT=32 SQLITE_USE_URI=0
  SQLITE_OMIT_LOAD_EXTENSION)
if(MSVC)
  target_compile_options(di_sqlite PRIVATE /w)
else()
  target_compile_options(di_sqlite PRIVATE -w)
  target_link_libraries(di_sqlite PUBLIC ${CMAKE_DL_LIBS} m)
endif()
# 守り (lorica_harden_target) は CMakeLists.txt で di_harden(di_sqlite SERVER C_SOURCES) として掛ける。
