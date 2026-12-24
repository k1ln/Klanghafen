find_program(HAFEN_CARGO cargo HINTS $ENV{HOME}/.cargo/bin $ENV{USERPROFILE}/.cargo/bin REQUIRED)
set(_cargo_target ${CMAKE_BINARY_DIR}/cargo)
hafen_dsp(rust SOURCES Cargo.toml src/lib.rs
    COMMAND ${HAFEN_CARGO} build --quiet --release --target wasm32-unknown-unknown
            --manifest-path ${CMAKE_CURRENT_LIST_DIR}/Cargo.toml --target-dir ${_cargo_target}
    COMMAND ${CMAKE_COMMAND} -E copy ${_cargo_target}/wasm32-unknown-unknown/release/gain.wasm ${DSP_WASM})
