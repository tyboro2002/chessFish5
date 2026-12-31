cmake_minimum_required(VERSION 3.21)
project(ChessFish5)

set(CMAKE_CXX_STANDARD 23)

# Prefer GLVND/avoid FindOpenGL dev warning
cmake_policy(SET CMP0072 NEW)

# collect sources once and reuse for both targets
set(SRC_FILES
    main.cpp
    Board.h
    magicgen/generate_bishop_magics.h
    magicgen/generate_rook_magics.h
    magicgen/generate_bishop_magics.cpp
    magicgen/generate_rook_magics.cpp
    magicgen/test_rook_runtime_check.cpp
    magicgen/test_rook_runtime_check.h
    tests/Moves.h
    tests/General.h
    engines/Utils.h
    engines/Random.h
    engines/General.h
    engines/Minimax.h
    engines/MonteCarlo.h
    # Add other .cpp files here if you have them
)

# GUI executable (no UCI define)
add_executable(ChessFish5 ${SRC_FILES})
target_compile_options(ChessFish5 PRIVATE
    $<$<CONFIG:Release>:-O3>
    $<$<CONFIG:RelWithDebInfo>:-O3>
    $<$<CONFIG:Release>:-march=native>
    $<$<CONFIG:RelWithDebInfo>:-march=native>
)

# UCI executable: compile with UCI symbol
add_executable(ChessFish5UCI ${SRC_FILES})
target_compile_definitions(ChessFish5UCI PRIVATE UCI)
target_compile_options(ChessFish5UCI PRIVATE
    $<$<CONFIG:Release>:-O3>
    $<$<CONFIG:RelWithDebInfo>:-O3>
    $<$<CONFIG:Release>:-march=native>
    $<$<CONFIG:RelWithDebInfo>:-march=native>
)

find_package(PNG REQUIRED)
find_package(Threads REQUIRED) # engine search runs on a background thread
find_package(OpenGL REQUIRED)

target_include_directories(ChessFish5 PRIVATE
    ${PNG_INCLUDE_DIRS}
    ${OPENGL_INCLUDE_DIR}
    ${CMAKE_SOURCE_DIR}/visuals
)
target_include_directories(ChessFish5UCI PRIVATE
    ${PNG_INCLUDE_DIRS}
    ${OPENGL_INCLUDE_DIR}
    ${CMAKE_SOURCE_DIR}/visuals
)

target_link_libraries(ChessFish5
    ${PNG_LIBRARIES}
    ${OPENGL_LIBRARIES}
    X11
    Threads::Threads
)
target_link_libraries(ChessFish5UCI
    ${PNG_LIBRARIES}
    ${OPENGL_LIBRARIES}
    X11
    Threads::Threads
)

# The NNUE net of this version. Released nets live in nnue/release/ (tracked by git, see its README.md);
# training output in nnue/nets/ is git-ignored. The UCI engine has this net built in (NNUE_EMBED_FILE: no file needed
# at runtime, so builds of old tags keep their own net); the UCI option EvalFile can load another one.
set(NNUE_RELEASE_NET "${CMAKE_SOURCE_DIR}/nnue/release/v16.1nnue-768-2x128-1.nnue")
target_compile_definitions(ChessFish5UCI PRIVATE
    NNUE_EMBED_FILE="${NNUE_RELEASE_NET}"
    NNUE_DEFAULT_NET="${NNUE_RELEASE_NET}")
# main.cpp embeds the net (via uci/UCIEngine.h): rebuild it when the net file changes
set_source_files_properties(main.cpp PROPERTIES OBJECT_DEPENDS "${NNUE_RELEASE_NET}")

# Let the GUI find the piece images no matter which folder it is started from
target_compile_definitions(ChessFish5 PRIVATE CHESSFISH_ASSETS_DIR="${CMAKE_SOURCE_DIR}/assets")
target_compile_definitions(ChessFish5UCI PRIVATE CHESSFISH_ASSETS_DIR="${CMAKE_SOURCE_DIR}/assets")


# Elo test against Stockfish: separate headless program, no GUI libraries needed.
# Settings (Stockfish path, levels, number of games, configurations) are in elotest/settings.hpp.
add_executable(ChessFishEloTest elotest/EloTest.cpp)
target_compile_options(ChessFishEloTest PRIVATE
    $<$<CONFIG:Release>:-O3>
    $<$<CONFIG:RelWithDebInfo>:-O3>
    $<$<CONFIG:Release>:-march=native>
    $<$<CONFIG:RelWithDebInfo>:-march=native>
)
target_link_libraries(ChessFishEloTest Threads::Threads)

# Elo test results go to elotest/results in this project (one pair of files per run),
# wherever ChessFishEloTest is started from. Change RESULTS_DIR in elotest/settings.hpp to override.
target_compile_definitions(ChessFishEloTest PRIVATE ELOTEST_RESULTS_DIR="${CMAKE_SOURCE_DIR}/elotest/results")

# Compare test: your current engine against older versions of itself (versions/chessfish-*,
# built with comparetest/build_version.sh). Settings are in comparetest/settings.hpp.
# Both sides run as UCI programs; "current" is the ChessFish5UCI built from this code, so
# building this target always builds that first.
add_executable(ChessFishCompareTest comparetest/CompareTest.cpp)
target_compile_options(ChessFishCompareTest PRIVATE
    $<$<CONFIG:Release>:-O3>
    $<$<CONFIG:RelWithDebInfo>:-O3>
)
target_link_libraries(ChessFishCompareTest Threads::Threads)
add_dependencies(ChessFishCompareTest ChessFish5UCI)
target_compile_definitions(ChessFishCompareTest PRIVATE
    COMPARETEST_CURRENT_ENGINE="$<TARGET_FILE:ChessFish5UCI>"
    COMPARETEST_PROJECT_DIR="${CMAKE_SOURCE_DIR}"
    COMPARETEST_RESULTS_DIR="${CMAKE_SOURCE_DIR}/comparetest/results")

# CCRL test: your engine against engines with a known CCRL Blitz rating, with a real clock;
# estimates its CCRL Blitz rating. Settings are in ccrltest/settings.hpp; the opponents are
# downloaded from GitHub and built by ccrltest/build_opponents.sh the first time. Results go to
# ccrltest/results (open ccrltest/viewer.html to see them). Like the compare test, ref "" uses the
# ChessFish5UCI built from this code, so building this target always builds that first.
add_executable(ChessFishCCRLTest ccrltest/CcrlTest.cpp)
target_compile_options(ChessFishCCRLTest PRIVATE
    $<$<CONFIG:Release>:-O3>
    $<$<CONFIG:RelWithDebInfo>:-O3>
)
target_link_libraries(ChessFishCCRLTest Threads::Threads)
add_dependencies(ChessFishCCRLTest ChessFish5UCI)
target_compile_definitions(ChessFishCCRLTest PRIVATE
    CCRLTEST_CURRENT_ENGINE="$<TARGET_FILE:ChessFish5UCI>"
    CCRLTEST_PROJECT_DIR="${CMAKE_SOURCE_DIR}"
    CCRLTEST_RESULTS_DIR="${CMAKE_SOURCE_DIR}/ccrltest/results")

# Move-generation tests (perft, unique root moves, side flips, HasAnyLegalMove) without the GUI.
# Run: ChessFishTests  (exit code 0 = all passed), or `ctest` in the build folder.
add_executable(ChessFishTests tests/main_tests.cpp)
target_link_libraries(ChessFishTests Threads::Threads)   # the UCI tests run the UCI loop, which searches on a thread
target_compile_options(ChessFishTests PRIVATE
    $<$<CONFIG:Release>:-O3>
    $<$<CONFIG:RelWithDebInfo>:-O3>
    $<$<CONFIG:Release>:-march=native>
    $<$<CONFIG:RelWithDebInfo>:-march=native>
)
enable_testing()
add_test(NAME MoveGenerationTests COMMAND ChessFishTests)

# Timing benchmark without the GUI: perft speed, move functions, evaluation and search speed.
# Settings in timing/settings.hpp (command-line arguments override them). Results: timing/results.
add_executable(ChessFishTiming timing/main_timing.cpp)
target_compile_options(ChessFishTiming PRIVATE
    $<$<CONFIG:Release>:-O3>
    $<$<CONFIG:RelWithDebInfo>:-O3>
    $<$<CONFIG:Release>:-march=native>
    $<$<CONFIG:RelWithDebInfo>:-march=native>
)
target_compile_definitions(ChessFishTiming PRIVATE
    TIMING_RESULTS_DIR="${CMAKE_SOURCE_DIR}/timing/results"
    TIMING_PROJECT_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(ChessFishTiming Threads::Threads)

# NNUE data generator (phase 3): self-play games -> training positions "<fen> | <score> | <result>".
# Run: ChessFishDatagen [--net <embedded>|<empty>|<file>] [games] [depth] [seed] [file]  (see nnue/datagen/main_datagen.cpp).
# A file name without a folder goes into nnue/data/ of this project (git-ignored).
add_executable(ChessFishDatagen nnue/datagen/main_datagen.cpp)
target_compile_options(ChessFishDatagen PRIVATE
    $<$<CONFIG:Release>:-O3>
    $<$<CONFIG:RelWithDebInfo>:-O3>
    $<$<CONFIG:Release>:-march=native>
    $<$<CONFIG:RelWithDebInfo>:-march=native>
)
target_compile_definitions(ChessFishDatagen PRIVATE DATAGEN_DATA_DIR="${CMAKE_SOURCE_DIR}/nnue/data")
# The release net built in, as in ChessFish5UCI: the default evaluation of the data generator (--net <embedded>)
target_compile_definitions(ChessFishDatagen PRIVATE NNUE_EMBED_FILE="${NNUE_RELEASE_NET}")
set_source_files_properties(nnue/datagen/main_datagen.cpp PROPERTIES OBJECT_DEPENDS "${NNUE_RELEASE_NET}")

# NNUE trainer (phase 4): trains the network on the data from ChessFishDatagen.
# Run: ChessFishTrainer [options] [files or folders]  (see nnue/trainer/main_trainer.cpp).
# Default data: all .txt files in nnue/data/. The nets go to nnue/nets/<name>-e<epoch>.nnue, the log of each
# run to nnue/trainer/results/<name>.csv (charts: open nnue/trainer/viewer.html and add that folder).
add_executable(ChessFishTrainer nnue/trainer/main_trainer.cpp)
target_compile_options(ChessFishTrainer PRIVATE
    $<$<CONFIG:Release>:-O3>
    $<$<CONFIG:RelWithDebInfo>:-O3>
    $<$<CONFIG:Release>:-march=native>
    $<$<CONFIG:RelWithDebInfo>:-march=native>
)
target_link_libraries(ChessFishTrainer Threads::Threads)
target_compile_definitions(ChessFishTrainer PRIVATE
    TRAINER_DATA_DIR="${CMAKE_SOURCE_DIR}/nnue/data"
    TRAINER_NETS_DIR="${CMAKE_SOURCE_DIR}/nnue/nets"
    TRAINER_RESULTS_DIR="${CMAKE_SOURCE_DIR}/nnue/trainer/results")
