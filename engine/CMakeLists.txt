# The Wanderline engine. Plain C++17, no JUCE, no plugin code: the melody (your script), the transport grid and the note keeper.

add_library(wanderline_engine STATIC
    src/Walker.cpp
    src/Engine.cpp
)

target_include_directories(wanderline_engine PUBLIC include)
target_compile_features(wanderline_engine PUBLIC cxx_std_17)

# The melody's choices depend on exact floating-point sums (the same ones the script makes). Apple Silicon compilers would
# otherwise merge a multiply and an add into one differently rounded step.
if(NOT MSVC)
    target_compile_options(wanderline_engine PUBLIC -ffp-contract=off)
endif()

if(WANDERLINE_BUILD_TESTS)
    add_executable(wanderline_engine_test tests/engine_test.cpp)
    target_link_libraries(wanderline_engine_test PRIVATE wanderline_engine)
    add_test(NAME engine COMMAND wanderline_engine_test)
    add_executable(wl_replay tests/wl_replay.cpp)       # used by tools/parity/compare.js
    target_link_libraries(wl_replay PRIVATE wanderline_engine)
endif()
