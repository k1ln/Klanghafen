# hafen_add_plugin(<target> SOURCES <files...>) builds <target>.vst3
function(hafen_add_plugin target)
    cmake_parse_arguments(ARG "" "" "SOURCES" ${ARGN})
    smtg_add_vst3plugin(${target}
        ${ARG_SOURCES}
        ${HAFEN_ROOT}/src/vst3/wrapper.cpp
        ${vst3sdk_SOURCE_DIR}/public.sdk/source/vst/vstsinglecomponenteffect.cpp)
    target_link_libraries(${target} PRIVATE sdk)
    target_include_directories(${target} PRIVATE ${HAFEN_ROOT}/include)
    target_compile_features(${target} PRIVATE cxx_std_20)
    if(APPLE)
        smtg_target_set_bundle(${target}
            BUNDLE_IDENTIFIER "org.klanghafen.${target}"
            COMPANY_NAME "Klanghafen")
    endif()
endfunction()
