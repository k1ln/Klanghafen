# LV2: the plugin and its window are two libraries in a folder, next to text files that describe
# them (tools/lv2.py). Results land in build/plugins/LV2/.
option(HAFEN_LV2 "Also build every plugin as LV2" ON)

if(APPLE)
    set(HAFEN_LV2_WINDOW CocoaUI)
elseif(WIN32)
    set(HAFEN_LV2_WINDOW WindowsUI)
else()
    set(HAFEN_LV2_WINDOW X11UI)
endif()

# hafen_add_lv2(<target of hafen_add_plugin> <plugin folder> <folder with plugin_manifest.h>)
function(hafen_add_lv2 target dir gen)
    set(bundle ${CMAKE_BINARY_DIR}/plugins/LV2/${target}.lv2)
    add_library(${target}_lv2 MODULE ${HAFEN_ROOT}/core/lv2/plugin.cpp)
    add_library(${target}_lv2ui MODULE ${HAFEN_ROOT}/core/lv2/ui.cpp)
    set_target_properties(${target}_lv2 PROPERTIES OUTPUT_NAME ${target})
    set_target_properties(${target}_lv2ui PROPERTIES OUTPUT_NAME ${target}_ui)
    foreach(library ${target}_lv2 ${target}_lv2ui)
        # $<1:...> keeps Visual Studio from adding a folder per configuration. The import library
        # Windows writes beside a module needs a folder of its own: the CLAP has the same name.
        set_target_properties(${library} PROPERTIES PREFIX "" CXX_VISIBILITY_PRESET hidden
            LIBRARY_OUTPUT_DIRECTORY "$<1:${bundle}>"
            ARCHIVE_OUTPUT_DIRECTORY "$<1:${CMAKE_BINARY_DIR}/lv2-lib/${library}>")
        # The window takes only the page and the presets out of the plugin's library.
        target_link_libraries(${library} PRIVATE ${target}_impl)
        target_include_directories(${library} PRIVATE ${gen} ${lv2_SOURCE_DIR}/include)
        if(MSVC)
            target_compile_options(${library} PRIVATE /utf-8)
        endif()
    endforeach()

    set(listing ${gen}/lv2.stamp)
    add_custom_command(OUTPUT ${listing}
        COMMAND ${Python3_EXECUTABLE} ${HAFEN_ROOT}/tools/lv2.py ${dir} ${bundle}
                $<TARGET_FILE_NAME:${target}_lv2> $<TARGET_FILE_NAME:${target}_lv2ui> ${HAFEN_LV2_WINDOW}
        COMMAND ${CMAKE_COMMAND} -E touch ${listing}
        DEPENDS ${dir}/plugin.json ${HAFEN_ROOT}/tools/lv2.py ${HAFEN_ROOT}/tools/manifest.py VERBATIM)
    add_custom_target(${target}_lv2ttl ALL DEPENDS ${listing})
    set_property(GLOBAL APPEND PROPERTY HAFEN_LV2_PLUGINS ${target})

    # Other people's reading of the description files, where the tools for it are installed.
    find_program(HAFEN_LV2INFO lv2info)
    if(HAFEN_LV2INFO)
        file(READ ${dir}/plugin.json json)
        string(JSON id GET "${json}" id)
        add_test(NAME lv2info_${target} COMMAND ${HAFEN_LV2INFO} urn:klanghafen:${id})
        set_tests_properties(lv2info_${target} PROPERTIES
            ENVIRONMENT "LV2_PATH=${CMAKE_BINARY_DIR}/plugins/LV2:/usr/lib/lv2")
    endif()
endfunction()

function(hafen_lv2_tests)
    add_executable(lv2_test ${HAFEN_ROOT}/core/test/lv2_test.cpp)
    target_include_directories(lv2_test PRIVATE ${lv2_SOURCE_DIR}/include ${choc_SOURCE_DIR})
    target_link_libraries(lv2_test PRIVATE ${CMAKE_DL_LIBS})
    add_executable(lv2_ui_test ${HAFEN_ROOT}/core/test/lv2_ui_test.cpp)
    target_include_directories(lv2_ui_test PRIVATE ${lv2_SOURCE_DIR}/include ${choc_SOURCE_DIR})
    target_link_libraries(lv2_ui_test PRIVATE ${CMAKE_DL_LIBS})
    if(APPLE)
        target_link_libraries(lv2_ui_test PRIVATE "-framework Cocoa" "-framework WebKit")
    elseif(UNIX)
        target_link_libraries(lv2_ui_test PRIVATE PkgConfig::HAFEN_GTK PkgConfig::HAFEN_WEBKIT)
    endif()

    get_property(plugins GLOBAL PROPERTY HAFEN_LV2_PLUGINS)
    set(bundles ${CMAKE_BINARY_DIR}/plugins/LV2)
    foreach(_case "HafenGain_c:gain" "HafenCompressor:compressor" "HafenSynth:synth" "HafenProbe:probe")
        string(REPLACE ":" ";" _case ${_case})
        list(GET _case 0 _target)
        list(GET _case 1 _scenario)
        if(_target IN_LIST plugins)
            add_dependencies(lv2_test ${_target}_lv2 ${_target}_lv2ttl)
            add_test(NAME lv2_${_scenario} COMMAND lv2_test ${bundles}/${_target}.lv2 ${_target} ${_scenario})
        endif()
    endforeach()
    if("HafenProbe" IN_LIST plugins)
        add_dependencies(lv2_ui_test HafenProbe_lv2 HafenProbe_lv2ui)
        add_test(NAME lv2_window COMMAND lv2_ui_test
            $<TARGET_FILE:HafenProbe_lv2> $<TARGET_FILE:HafenProbe_lv2ui>)
        set_tests_properties(lv2_window PROPERTIES TIMEOUT 200)
    endif()
endfunction()
