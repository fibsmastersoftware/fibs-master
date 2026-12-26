cmake_minimum_required(VERSION 3.25)
project(FIBSMaster VERSION 1.2 LANGUAGES C CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static CRT so the game is a single self-contained .exe
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
if(MSVC)
  add_compile_options(/utf-8 /EHsc)
endif()

# ---- GNU Backgammon neural-net evaluator (gnubg-nn 0.17, GPL v3; third_party/gnubg-nn) ----
set(GNUBG_DIR ${CMAKE_SOURCE_DIR}/third_party/gnubg-nn)
add_library(gnubgnn STATIC
  ${GNUBG_DIR}/eval.c ${GNUBG_DIR}/inputs.c ${GNUBG_DIR}/positionid.c ${GNUBG_DIR}/mt19937int.c
  ${GNUBG_DIR}/pub_eval.c ${GNUBG_DIR}/eggmoveg.c ${GNUBG_DIR}/bearoffdb.c
  ${GNUBG_DIR}/bearoffgammon.cc ${GNUBG_DIR}/osr.cc ${GNUBG_DIR}/racebg.cc
  ${GNUBG_DIR}/lib/neuralnet.c ${GNUBG_DIR}/lib/hash.c ${GNUBG_DIR}/bearoff1.c
)
file(GLOB GNUBG_ANALYZE ${GNUBG_DIR}/analyze/*.cc)
target_sources(gnubgnn PRIVATE ${GNUBG_ANALYZE})
target_include_directories(gnubgnn PUBLIC ${GNUBG_DIR} ${GNUBG_DIR}/lib ${GNUBG_DIR}/analyze)
target_compile_definitions(gnubgnn PRIVATE HAVE_CONFIG_H=1 _CRT_SECURE_NO_WARNINGS)
set_target_properties(gnubgnn PROPERTIES CXX_STANDARD 14)
if(MSVC)
  target_compile_options(gnubgnn PRIVATE /W0 /permissive)
  add_compile_options(/W4 /permissive-)  # our own targets, defined below
endif()

# ---- core: rules, match, dice (no UI) ----
add_library(bgcore STATIC
  src/core/dice.cpp
  src/core/bearoff.cpp
  src/core/records.cpp
  src/core/dice_stats.cpp
  src/core/board.cpp
  src/core/rules.cpp
  src/core/match.cpp
  src/core/ai.cpp
  src/core/gnubg_engine.cpp
  src/core/fibs_record.cpp
  src/core/match_record.cpp
  src/core/review.cpp
  src/core/engine_task.cpp
  src/net/clip.cpp
  src/net/fibs_recorder.cpp
)
target_include_directories(bgcore PUBLIC src)
target_link_libraries(bgcore PUBLIC bcrypt gnubgnn)

# ---- the game ----
add_executable(FIBSMaster WIN32
  src/ui/main.cpp
  src/ui/app.cpp
  src/ui/online.cpp
  src/ui/lobby.cpp
  src/ui/console.cpp
  src/ui/render.cpp
  src/ui/boards.cpp
  src/ui/guide.cpp
  src/ui/board_editor.cpp
  src/ui/scenes.cpp
  src/ui/scenes_exotic.cpp
  src/ui/celebrate.cpp
  src/ui/logo.cpp
  src/ui/sound_waves.cpp
  src/ui/review.cpp
  src/ui/watch.cpp
  src/ui/sound.cpp
  src/ui/people.cpp
  src/ui/study.cpp
  src/ui/setup.cpp
  src/ui/engine_helper.cpp
  src/ui/deep.cpp
  src/net/fibs_conn.cpp
  src/ui/fibsmaster.manifest
  src/ui/fibsmaster.rc
)
file(GLOB GUIDE_PICTURES ${CMAKE_SOURCE_DIR}/assets/guide/*.png)
set_source_files_properties(src/ui/fibsmaster.rc PROPERTIES OBJECT_DEPENDS "${GUIDE_PICTURES}")
target_link_libraries(FIBSMaster PRIVATE bgcore d2d1 dwrite ws2_32 comctl32 credui windowscodecs ole32 oleaut32 comdlg32 winmm)
# ---- console tools / tests ----
add_executable(dicetest tools/dicetest.cpp)
target_link_libraries(dicetest PRIVATE bgcore)

# Exact comparison of bear-off methods (see tools/bearoff_study.cpp)
add_executable(bearoff_study tools/bearoff_study.cpp)
target_link_libraries(bearoff_study PRIVATE bgcore)
# The same from the start of the race (see tools/race_study.cpp)
add_executable(race_study tools/race_study.cpp)
target_link_libraries(race_study PRIVATE bgcore)
add_executable(ai_levels tools/ai_levels.cpp)
target_link_libraries(ai_levels PRIVATE bgcore)
# Quality of the computer's cube decisions at each level
add_executable(cube_levels tools/cube_levels.cpp)
target_link_libraries(cube_levels PRIVATE bgcore)
# Review of match records or FIBS session logs in the console
add_executable(review tools/review.cpp)
target_link_libraries(review PRIVATE bgcore)
# GNU 3-ply against 2-ply: time and different decisions
add_executable(ply_study tools/ply_study.cpp)
target_link_libraries(ply_study PRIVATE bgcore)
add_executable(bgtests tests/tests.cpp src/ui/sound_waves.cpp)
target_link_libraries(bgtests PRIVATE bgcore)
target_compile_definitions(bgtests PRIVATE GNUBG_WEIGHTS_FOR_TESTS="${GNUBG_DIR}/nngnubg.weights")

enable_testing()
add_test(NAME core_tests COMMAND bgtests)
