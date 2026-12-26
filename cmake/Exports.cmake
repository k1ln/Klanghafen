# Plugins with a pool can export themselves as products (core/host/product.h). For that the program
# is every format at once, so that each format can be made from whichever one is open:
#   macOS          the Audio Unit's program also gets the VST3 and LV2 entry points
#   Windows/Linux  the VST3's program also gets the LV2 ones (it has CLAP's already)
# and the other formats get a copy of it. The standalone app of an export is clap-wrapper's, with a
# clap_entry that loads the plugin lying beside it (core/standalone/loader.cpp).

# hafen_one_program(<target> <plugin folder> <generated folder> <name>)
# Sets ${target}_exports to the target that must be built before the bundles are sealed.
function(hafen_one_program target dir gen name)
    if(APPLE)
        set(all ${target}_auv2)
        set(others ${target}_clap ${target}_vst3)
        target_sources(${all} PRIVATE ${clap_wrapper_SOURCE_DIR}/src/wrapasvst3_export_entry.cpp)
        target_link_libraries(${all} PRIVATE ${target}_vst3-clap-wrapper-vst3-lib)
        target_link_options(${all} PRIVATE -Wl,-u,_bundleEntry -Wl,-u,_bundleExit)
    else()
        set(all ${target}_vst3)
        set(others ${target}_clap)
    endif()
    target_compile_definitions(${target}_impl PRIVATE HAFEN_ONE_PROGRAM)

    if(HAFEN_LV2)
        target_sources(${all} PRIVATE ${HAFEN_ROOT}/core/lv2/plugin.cpp ${HAFEN_ROOT}/core/lv2/ui.cpp)
        target_include_directories(${all} PRIVATE ${gen} ${lv2_SOURCE_DIR}/include)
        add_custom_command(OUTPUT ${gen}/export_lv2.h
            COMMAND ${Python3_EXECUTABLE} ${HAFEN_ROOT}/tools/lv2.py --template ${dir} ${gen}/export_lv2.h
                    ${HAFEN_LV2_WINDOW}
            DEPENDS ${dir}/plugin.json ${HAFEN_ROOT}/tools/lv2.py ${HAFEN_ROOT}/tools/manifest.py VERBATIM)
        target_sources(${target}_impl PRIVATE ${gen}/export_lv2.h)
        target_compile_definitions(${target}_impl PRIVATE HAFEN_EXPORT_LV2)
    endif()

    set(copies "")
    foreach(other IN LISTS others)
        list(APPEND copies COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:${all}> $<TARGET_FILE:${other}>)
    endforeach()

    if(HAFEN_STANDALONE)
        set(loader ${target}_loader)
        add_executable(${loader})
        target_link_libraries(${loader} PRIVATE clap ${CMAKE_DL_LIBS})
        target_add_standalone_wrapper(TARGET ${loader}
            OUTPUT_NAME "${name}"
            STATICALLY_LINKED_CLAP_ENTRY TRUE
            BUNDLE_IDENTIFIER "org.klanghafen.loader"
            BUNDLE_VERSION 1.0)
        target_sources(${loader} PRIVATE ${HAFEN_ROOT}/core/standalone/loader.cpp)
        set_target_properties(${loader} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_BINARY_DIR}/loader/${target}>")
        if(NOT APPLE) # one file, kept in the program
            add_custom_command(OUTPUT ${gen}/export_loader.h
                COMMAND ${CMAKE_COMMAND} -DIN=$<TARGET_FILE:${loader}> -DOUT=${gen}/export_loader.h
                        -DNAME=standaloneProgram -P ${HAFEN_ROOT}/cmake/Embed.cmake
                DEPENDS ${loader} ${HAFEN_ROOT}/cmake/Embed.cmake VERBATIM)
            target_sources(${target}_impl PRIVATE ${gen}/export_loader.h)
            target_compile_definitions(${target}_impl PRIVATE HAFEN_EXPORT_LOADER)
        endif()
    endif()

    if(APPLE)
        # The names each kind of bundle goes by, and the app's launcher: into every bundle, as any
        # of them may be the one that exports.
        foreach(to ${all} ${others})
            set(formats $<TARGET_BUNDLE_CONTENT_DIR:${to}>/Resources/formats)
            list(APPEND copies COMMAND ${CMAKE_COMMAND} -E make_directory ${formats})
            foreach(pair "vst3|${target}_vst3" "component|${target}_auv2" "clap|${target}_clap")
                string(REPLACE "|" ";" pair "${pair}")
                list(GET pair 0 kind)
                list(GET pair 1 from)
                list(APPEND copies COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_BUNDLE_CONTENT_DIR:${from}>/Info.plist ${formats}/${kind}.plist)
            endforeach()
            if(HAFEN_STANDALONE)
                list(APPEND copies COMMAND ${CMAKE_COMMAND} -E copy_directory
                    $<TARGET_BUNDLE_CONTENT_DIR:${loader}> ${formats}/standalone)
            endif()
        endforeach()
    endif()

    add_custom_target(${target}_one ALL ${copies} VERBATIM)
    add_dependencies(${target}_one ${all} ${others})
    if(HAFEN_STANDALONE AND APPLE)
        add_dependencies(${target}_one ${loader})
    endif()
    if(TARGET ${target}_auv2_plist) # it writes the Audio Unit's Info.plist
        add_dependencies(${target}_one ${target}_auv2_plist)
    endif()
    set(${target}_exports ${target}_one PARENT_SCOPE)
endfunction()
