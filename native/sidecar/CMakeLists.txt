# sidecar/<name>/ を 1 つの静的ライブラリ (テストから直接呼ぶ) と、main.cpp だけの実行ファイルにする。
function(di_add_sidecar name executable)
  file(GLOB sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${name}/*.cpp)
  list(FILTER sources EXCLUDE REGEX "/main\\.cpp$")
  add_library(di_${name} STATIC ${sources})
  target_include_directories(di_${name} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(di_${name} PUBLIC di_app)
  add_executable(${executable} ${name}/main.cpp)
  target_link_libraries(${executable} PRIVATE di_${name})
  foreach(target di_${name} ${executable})
    di_target_warnings(${target})
    di_harden(${target} SERVER)
  endforeach()
  set_target_properties(${executable} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin" RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin")
  install(TARGETS ${executable} RUNTIME DESTINATION bin)
endfunction()

di_add_sidecar(spec_extract discutere-spec-extract)
di_add_sidecar(worker_home discutere-worker)

# PDFium は実行ファイルの隣に置いて読む (Windows は DLL の探し方、Linux は $ORIGIN)。
target_link_libraries(di_spec_extract PUBLIC di_pdfium)
set_target_properties(discutere-spec-extract PROPERTIES BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "$ORIGIN")
add_custom_command(TARGET discutere-spec-extract POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:di_pdfium> $<TARGET_FILE_DIR:discutere-spec-extract> VERBATIM)
install(FILES $<TARGET_FILE:di_pdfium> DESTINATION bin)
