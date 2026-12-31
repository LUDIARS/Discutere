# tests/**/<name>_tests.cpp を 1 本ずつ実行ファイルにして ctest に登録する。
# テスト名は <ディレクトリ>.<name> (例 base.json)。
file(GLOB_RECURSE DI_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*_tests.cpp)
foreach(source ${DI_TEST_SOURCES})
  file(RELATIVE_PATH rel ${CMAKE_CURRENT_SOURCE_DIR} ${source})
  get_filename_component(dir ${rel} DIRECTORY)
  get_filename_component(stem ${rel} NAME_WE)
  string(REGEX REPLACE "_tests$" "" stem ${stem})
  string(REPLACE "/" "." group "${dir}")
  if(group STREQUAL "")
    set(test_name ${stem})
  else()
    set(test_name ${group}.${stem})
  endif()
  string(REPLACE "." "_" target_name "di_test_${test_name}")
  add_executable(${target_name} ${source})
  target_include_directories(${target_name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  # テストは Beast で偽のサーバ (WebSocket 等) を立てることがあるので di_boost も使える。
  target_link_libraries(${target_name} PRIVATE di_app di_boost)
  if(group STREQUAL "sidecar")
    target_link_libraries(${target_name} PRIVATE di_${stem})
  endif()
  di_target_warnings(${target_name})
  # テストは、集成体の後ろの項目を省いて既定値に任せる書き方をよく使う (値は規格で決まっている)。
  # Clang の -Wextra だけがそれを警告するので、テストに限って外す。本体のコードでは有効のまま。
  if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(${target_name} PRIVATE -Wno-missing-field-initializers)
  endif()
  di_harden(${target_name})
  add_test(NAME ${test_name} COMMAND ${target_name})
  set_tests_properties(${test_name} PROPERTIES
    ENVIRONMENT "DI_TEST_FIXTURES=${CMAKE_CURRENT_SOURCE_DIR}/fixtures;DI_REPO_ROOT=${PROJECT_SOURCE_DIR}/.."
    TIMEOUT 120)
endforeach()

set_tests_properties(integrations.histrio_client flow.w4p_flow_part4 PROPERTIES
  ENVIRONMENT_MODIFICATION "DISCUTERE_REPO_ROOT=set:${PROJECT_SOURCE_DIR}/..")

# 仕様書の抽出を、実際に別プロセスで起動して確かめる。
add_dependencies(di_test_flow_spec_source discutere-spec-extract)
set_tests_properties(flow.spec_source PROPERTIES
  ENVIRONMENT_MODIFICATION "DISCUTERE_SIDECAR_DIR=set:$<TARGET_FILE_DIR:discutere-spec-extract>")
# Windows では PDFium の DLL を PATH から探す (Linux は rpath)。
if(WIN32)
  set_tests_properties(sidecar.spec_extract PROPERTIES
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:di_pdfium>")
endif()

# fuzz の入口と、その回帰用の実行ファイル (tests/fuzz/CMakeLists.txt)。
add_subdirectory(fuzz)

# Lorica が実際に掛かっているかをビルドの結果から見るテスト (tests/lorica_applied/CMakeLists.txt)。
add_subdirectory(lorica_applied)
