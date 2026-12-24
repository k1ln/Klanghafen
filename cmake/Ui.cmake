# hafen_ui: the plugin window, and the files of ui/ built into the plugin.
set(_ui_gen ${CMAKE_BINARY_DIR}/generated/ui)
file(GLOB_RECURSE _ui_files CONFIGURE_DEPENDS ${HAFEN_ROOT}/ui/*)
add_custom_command(OUTPUT ${_ui_gen}/ui_files.h
    COMMAND ${CMAKE_COMMAND} -DDIR=${HAFEN_ROOT}/ui -DOUT=${_ui_gen}/ui_files.h -P ${HAFEN_ROOT}/cmake/EmbedUi.cmake
    DEPENDS ${_ui_files} ${HAFEN_ROOT}/cmake/EmbedUi.cmake VERBATIM)

add_library(hafen_ui STATIC ${HAFEN_ROOT}/core/ui/files.cpp ${_ui_gen}/ui_files.h)
target_include_directories(hafen_ui PUBLIC ${HAFEN_ROOT}/core/ui ${choc_SOURCE_DIR} PRIVATE ${_ui_gen})
set_target_properties(hafen_ui PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden)
if(HAFEN_DEV) # the page is read from ui/ and reloads when it changes
    target_compile_definitions(hafen_ui PRIVATE HAFEN_DEV_UI="${HAFEN_ROOT}/ui")
endif()

if(APPLE)
    target_sources(hafen_ui PRIVATE ${HAFEN_ROOT}/core/ui/editor_native.cpp)
    target_link_libraries(hafen_ui PUBLIC "-framework Cocoa" "-framework WebKit")
elseif(WIN32)
    target_sources(hafen_ui PRIVATE ${HAFEN_ROOT}/core/ui/editor_native.cpp)
    target_compile_definitions(hafen_ui PUBLIC NOMINMAX)
else()
    # The WebView is a program of its own, built into the plugin. See core/ui/editor_linux.cpp.
    find_package(PkgConfig REQUIRED)
    pkg_search_module(HAFEN_WEBKIT REQUIRED IMPORTED_TARGET webkit2gtk-4.1 webkit2gtk-4.0)
    pkg_check_modules(HAFEN_GTK REQUIRED IMPORTED_TARGET gtk+-3.0)
    add_executable(hafen_ui_helper ${HAFEN_ROOT}/core/ui/helper_linux.cpp ${HAFEN_ROOT}/core/ui/editor_native.cpp)
    target_include_directories(hafen_ui_helper PRIVATE ${HAFEN_ROOT}/core/ui ${choc_SOURCE_DIR})
    target_link_libraries(hafen_ui_helper PRIVATE PkgConfig::HAFEN_WEBKIT PkgConfig::HAFEN_GTK)
    target_link_options(hafen_ui_helper PRIVATE -s)
    add_custom_command(OUTPUT ${_ui_gen}/ui_helper.h
        COMMAND ${CMAKE_COMMAND} -DIN=$<TARGET_FILE:hafen_ui_helper> -DOUT=${_ui_gen}/ui_helper.h -DNAME=ui_helper
                -P ${HAFEN_ROOT}/cmake/Embed.cmake
        DEPENDS hafen_ui_helper ${HAFEN_ROOT}/cmake/Embed.cmake VERBATIM)
    target_sources(hafen_ui PRIVATE ${HAFEN_ROOT}/core/ui/editor_linux.cpp ${_ui_gen}/ui_helper.h)
endif()

# Opens a real WebView. Linux needs a display (xvfb-run).
add_executable(ui_test ${HAFEN_ROOT}/core/test/ui_test.cpp)
target_link_libraries(ui_test PRIVATE hafen_ui)
if(UNIX AND NOT APPLE)
    target_link_libraries(ui_test PRIVATE PkgConfig::HAFEN_GTK PkgConfig::HAFEN_WEBKIT)
endif()
add_test(NAME ui COMMAND ui_test)
set_tests_properties(ui PROPERTIES TIMEOUT 200)
