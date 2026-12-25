# hafen_ui: the plugin window. hafen_ui_files(): the pages built into one plugin.
set(_ui_gen ${CMAKE_BINARY_DIR}/generated/ui)
add_library(hafen_ui STATIC)
target_include_directories(hafen_ui PUBLIC ${HAFEN_ROOT}/core/ui ${choc_SOURCE_DIR})
set_target_properties(hafen_ui PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden)

# hafen_ui_files(<target> <plugin folder> <folder for generated files> [<more folders>...])
# The pages of the plugin's ui/ folder, where it has one, over those of the folders plugin.json
# names in "ui", over those of ui/.
function(hafen_ui_files target dir gen)
    set(dirs "")
    if(EXISTS ${dir}/ui)
        list(APPEND dirs ${dir}/ui)
    endif()
    foreach(more IN LISTS ARGN)
        cmake_path(ABSOLUTE_PATH more BASE_DIRECTORY ${dir} NORMALIZE)
        list(APPEND dirs ${more})
    endforeach()
    list(APPEND dirs ${HAFEN_ROOT}/ui)
    set(files "")
    foreach(folder IN LISTS dirs)
        file(GLOB_RECURSE found CONFIGURE_DEPENDS ${folder}/*)
        list(APPEND files ${found})
    endforeach()
    list(JOIN dirs "|" joined)
    add_custom_command(OUTPUT ${gen}/ui_files.h
        COMMAND ${Python3_EXECUTABLE} ${HAFEN_ROOT}/tools/embed_ui.py ${gen}/ui_files.h ${dirs}
        DEPENDS ${files} ${HAFEN_ROOT}/tools/embed_ui.py VERBATIM)
    target_sources(${target} PRIVATE ${HAFEN_ROOT}/core/ui/files.cpp ${gen}/ui_files.h)
    target_include_directories(${target} PRIVATE ${gen})
    if(HAFEN_DEV) # the page is read from these folders and reloads when it changes
        target_compile_definitions(${target} PRIVATE HAFEN_DEV_UI="${joined}")
    endif()
endfunction()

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
    target_include_directories(hafen_ui PRIVATE ${_ui_gen})
endif()

# Opens a real WebView. Linux needs a display (xvfb-run).
add_executable(ui_test ${HAFEN_ROOT}/core/test/ui_test.cpp)
target_link_libraries(ui_test PRIVATE hafen_ui)
hafen_ui_files(ui_test ${HAFEN_ROOT}/core/test ${CMAKE_BINARY_DIR}/generated/ui_test)
if(UNIX AND NOT APPLE)
    target_link_libraries(ui_test PRIVATE PkgConfig::HAFEN_GTK PkgConfig::HAFEN_WEBKIT)
endif()
add_test(NAME ui COMMAND ui_test)
set_tests_properties(ui PROPERTIES TIMEOUT 200)
