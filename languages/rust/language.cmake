# Rust: the plugin folder is a crate whose library is called "plugin" (see Cargo.toml).
find_program(HAFEN_CARGO cargo HINTS $ENV{HOME}/.cargo/bin $ENV{USERPROFILE}/.cargo/bin REQUIRED)
set(_cargo_target ${CMAKE_BINARY_DIR}/cargo/${PLUGIN_FILE})
hafen_dsp(${PLUGIN_FILE}
    COMMAND ${HAFEN_CARGO} build --quiet --release --target wasm32-unknown-unknown
            --manifest-path ${PLUGIN_DIR}/Cargo.toml --target-dir ${_cargo_target}
    COMMAND ${CMAKE_COMMAND} -E copy ${_cargo_target}/wasm32-unknown-unknown/release/plugin.wasm ${DSP_WASM})
