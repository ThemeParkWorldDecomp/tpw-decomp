cmake_minimum_required(VERSION 3.20)
# The oldest macOS the launcher runs on: 11, the first with Apple Silicon. Without it a build runs only on the macOS it
# was built on and newer, so a release built on GitHub's macOS 15 would refuse every older Mac. Set before project().
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "The oldest macOS the launcher runs on")
project(tpw LANGUAGES C CXX)   # C for the vendored libraries (third_party/)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra -Wno-unused-parameter -ffp-contract=off -fwrapv)

# The bullfrog library's zlib unpacker (src/bullfrog/LbZLib.cpp) inflates with zlib, built from source here
# (third_party/zlib, static); no copy on the host is ever looked for.
add_subdirectory(third_party/zlib)
# The launcher's importer opens 7-Zip and RAR archives (assets/archive_source.cpp) with libarchive's readers of those two
# formats only, on liblzma's decoders, both built from source here as well (third_party/libarchive and third_party/xz,
# static, with a config.h written by hand; their NOTE.md files say what was kept).
add_subdirectory(third_party/xz)
add_subdirectory(third_party/libarchive)

# The differential tests' libraries (tests/, cmake/units/); tpw-port turns them off when it builds this tree as a subproject.
option(TPW_BUILD_TESTS "Build the differential tests' libraries" ON)
find_package(Python3 REQUIRED COMPONENTS Interpreter)   # cmake/slicer.cmake and the tests' scripts
set(TPW_TABLE_SOURCES tables/advisor_lines.cpp tables/AdvisorScoring_table.cpp tables/AdvisorBalance_table.cpp
    tables/AdvisorScorerSources.cpp)

file(GLOB_RECURSE TPW_SOURCES CONFIGURE_DEPENDS src/*.cpp)
list(APPEND TPW_SOURCES ${TPW_TABLE_SOURCES})
add_library(tpw STATIC ${TPW_SOURCES})
target_include_directories(tpw PUBLIC include)
target_link_libraries(tpw PUBLIC ZLIB::ZLIB)
# Copies of src files with only some of their definitions, for the test libraries (cmake/slicer.cmake).
include(cmake/slicer.cmake)
# The platform layer's sound module (platform/sound_module.cpp) defines these CSprocketsModule methods for the launcher,
# so the game library builds src/sound/CSprocketsModule.cpp without them.
tpw_slice(TARGET tpw NAME tpw SOURCES sound/CSprocketsModule.cpp DROP
  __ZN16CSprocketsModule11GetPositionEjR15TbSoundPosition   # CSprocketsModule::GetPosition(unsigned int, TbSoundPosition&)
  __ZN16CSprocketsModule11StopChannelEj   # CSprocketsModule::StopChannel(unsigned int)
  __ZN16CSprocketsModule12PauseChannelEj   # CSprocketsModule::PauseChannel(unsigned int)
  __ZN16CSprocketsModule16SetChannelVolumeEjR17TbSoundSampleInfo   # CSprocketsModule::SetChannelVolume(unsigned int, TbSoundSampleInfo&)
  __ZN16CSprocketsModule16SetSpeakerConfigERKN9TbSpeaker6ConfigE   # CSprocketsModule::SetSpeakerConfig(TbSpeaker::Config const&)
  __ZN16CSprocketsModule19SetListenerPositionERK15TbSoundPosition   # CSprocketsModule::SetListenerPosition(TbSoundPosition const&)
  __ZN16CSprocketsModule7StopAllEv   # CSprocketsModule::StopAll()
  __ZN16CSprocketsModule8PauseAllEv)   # CSprocketsModule::PauseAll()

# The launcher's asset library (assets/): the compiled-in manifest of the files a game folder must hold, found by content
# (devtools/make_manifest.py writes assets/manifest_data.inc by hand; no Python runs at build time).
# It also holds the container readers (folders, zip archives, 7-Zip and RAR archives, ISO 9660 and HFS images, MacBinary,
# cabinets, SHA-256); they need only zlib, liblzma and libarchive, so the library builds without SDL3. Their host tests read the player's own discs when TPW_GDI_ROOT,
# TPW_TEST_TRANSFER and TPW_TEST_EXPECT name them (TPW_TEST_SOURCES, or sources.txt in TPW_TEST_TRANSFER, says which file is
# which disc; TPW_TEST_SCRATCH for the Mac toast) and skip with a message otherwise.
# The importer (assets/importer.cpp) runs a drop on a worker thread.
find_package(Threads REQUIRED)
file(GLOB TPW_ASSETS_SOURCES CONFIGURE_DEPENDS assets/*.cpp)
add_library(tpw_assets STATIC ${TPW_ASSETS_SOURCES})
# include/: the PS2 converter's model pack (assets/ps2_convert.h includes include/Ps2Pack.h). tpw-port reads it from its
# copy of include/ with the overrides laid over it, as every target does.
target_include_directories(tpw_assets PUBLIC assets include)
target_link_libraries(tpw_assets PUBLIC ZLIB::ZLIB Threads::Threads PRIVATE LibArchive::LibArchive)
option(TPW_BUILD_ASSETS_TESTS "Build the asset readers' host tests" ON)
if(TPW_BUILD_ASSETS_TESTS)
  enable_testing()
  add_executable(tpw_assets_tests assets/tests/host_assets.cpp)
  target_link_libraries(tpw_assets_tests PRIVATE tpw_assets)
  # The archive fixtures (assets/tests/archives, uuencoded; README.md there says where each comes from).
  target_compile_definitions(tpw_assets_tests PRIVATE TPW_ARCHIVE_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/assets/tests/archives")
  add_test(NAME assets COMMAND tpw_assets_tests)
  # The importer's host test: synthetic drops always; with the discs (the variables above, TPW_TEST_SCRATCH for the
  # output trees) the US, European and Gold trees against devtools/import_originals.py and import_eur.py.
  add_executable(tpw_importer_tests assets/tests/host_importer.cpp)
  target_link_libraries(tpw_importer_tests PRIVATE tpw_assets)
  target_compile_definitions(tpw_importer_tests PRIVATE TPW_DEVTOOLS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/devtools"
                             TPW_ARCHIVE_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/assets/tests/archives")
  add_test(NAME importer COMMAND tpw_importer_tests)
  # The cards' gap list (DescribeEdition) on synthetic presence masks, and the US 1999 disc's fingerprints (pressing.h).
  add_executable(tpw_import_status_tests assets/tests/host_import_status.cpp)
  target_link_libraries(tpw_import_status_tests PRIVATE tpw_assets)
  add_test(NAME import_status COMMAND tpw_import_status_tests)
  add_executable(tpw_pressing_tests assets/tests/host_pressing.cpp)
  target_link_libraries(tpw_pressing_tests PRIVATE tpw_assets)
  add_test(NAME pressing COMMAND tpw_pressing_tests)
  # The Theme Park Inc converter's host test (fixtures built in code; TPW_TPI_DATA + TPW_TPI_TABLES run the real
  # conversion too). Its scratch tree goes into the build folder unless TPW_TEST_SCRATCH says otherwise.
  add_executable(tpw_tpi_convert_tests assets/tests/host_tpi_convert.cpp)
  target_link_libraries(tpw_tpi_convert_tests PRIVATE tpw_assets)
  target_compile_definitions(tpw_tpi_convert_tests PRIVATE TPW_TEST_BUILD_SCRATCH="${CMAKE_BINARY_DIR}/tpi-convert-test-scratch")
  add_test(NAME tpi_convert COMMAND tpw_tpi_convert_tests)
  # Theme Park Inc's shown item names (assets/tpi_names.h): string banks built in code, no game data.
  add_executable(tpw_tpi_names_tests assets/tests/host_tpi_names.cpp)
  target_link_libraries(tpw_tpi_names_tests PRIVATE tpw_assets)
  add_test(NAME tpi_names COMMAND tpw_tpi_names_tests)
  # The converter's terrain repair and obstacle merge (assets/tpi_terrain.h): synthetic meshes, TGAs and obstacle files, no game data.
  add_executable(tpw_tpi_terrain_tests assets/tests/host_tpi_terrain.cpp)
  target_link_libraries(tpw_tpi_terrain_tests PRIVATE tpw_assets)
  add_test(NAME tpi_terrain COMMAND tpw_tpi_terrain_tests)
  # The converter's island screen music (assets/tpi_lobby_music.h): a synthetic park music bank and map, no game data.
  add_executable(tpw_tpi_lobby_music_tests assets/tests/host_tpi_lobby_music.cpp)
  target_link_libraries(tpw_tpi_lobby_music_tests PRIVATE tpw_assets)
  add_test(NAME tpi_lobby_music COMMAND tpw_tpi_lobby_music_tests)
  # The Theme Park Inc island builder (assets/tpi_island.h): synthetic meshes, textures and wads, no game data; and the
  # tool that builds the islands from a Theme Park Inc folder for looking at them.
  add_executable(tpw_tpi_island_tests assets/tests/host_tpi_island.cpp)
  target_link_libraries(tpw_tpi_island_tests PRIVATE tpw_assets)
  add_test(NAME tpi_island COMMAND tpw_tpi_island_tests)
  add_executable(tpw_tpi_island_tool assets/tpi_island_tool.cpp)
  target_link_libraries(tpw_tpi_island_tool PRIVATE tpw_assets)
  # The islands' wave bands and their texture animations (assets/tpi_ripple.h), and the island screen's larger sea
  # (assets/tpi_lobby_sea.h): synthetic meshes and animations shaped as lobby.wad's, no game data.
  add_executable(tpw_tpi_ripple_tests assets/tests/host_tpi_ripple.cpp)
  target_link_libraries(tpw_tpi_ripple_tests PRIVATE tpw_assets)
  add_test(NAME tpi_ripple COMMAND tpw_tpi_ripple_tests)
  add_executable(tpw_tpi_lobby_sea_tests assets/tests/host_tpi_lobby_sea.cpp)
  target_link_libraries(tpw_tpi_lobby_sea_tests PRIVATE tpw_assets)
  add_test(NAME tpi_lobby_sea COMMAND tpw_tpi_lobby_sea_tests)
  # The PS2 Guest Models mod's converter (assets/ps2_convert.h): a synthetic DATA.WAD, model, animation set and TGA
  # built in code, no game data; and the command that converts a PS2 disc into a data folder.
  add_executable(tpw_ps2_convert_tests assets/tests/host_ps2_convert.cpp)
  target_link_libraries(tpw_ps2_convert_tests PRIVATE tpw_assets)
  target_compile_definitions(tpw_ps2_convert_tests PRIVATE TPW_TEST_BUILD_SCRATCH="${CMAKE_BINARY_DIR}/ps2-convert-test-scratch")
  add_test(NAME ps2_convert COMMAND tpw_ps2_convert_tests)
  # The European and Japanese discs (SLES_500.32, SLPS_200.48): synthetic images, a bin and cue and a folder of them,
  # through recognition and the import.
  add_test(NAME ps2_disc_releases COMMAND tpw_ps2_convert_tests --releases)
  add_executable(tpw_ps2_convert_tool assets/ps2_convert_tool.cpp)
  target_link_libraries(tpw_ps2_convert_tool PRIVATE tpw_assets)
endif()

if(TPW_BUILD_TESTS)
# Shared library with extern "C" wrappers for the Python differential tests (ctypes).
file(GLOB TPW_TEST_SHIMS CONFIGURE_DEPENDS tests/shim_*.cpp)
if(TPW_TEST_SHIMS)
  # The game functions the wrappers use, without the callees only the launcher provides (cmake/testshim.cmake). It is
  # an object library, so the wrappers' library links every kept function: a src file holds the functions of several
  # files of before the regroup, and an archive would give it only the copies something calls.
  include(cmake/testshim.cmake)
  include(cmake/legacy.cmake)
  add_library(tpw_testshim_game OBJECT ${TPW_TESTSHIM_SOURCES})
  tpw_slice(TARGET tpw_testshim_game NAME testshim KEEP ${TPW_TESTSHIM_KEEP})
  target_include_directories(tpw_testshim_game PUBLIC include)
  target_link_libraries(tpw_testshim_game PUBLIC ZLIB::ZLIB)
  add_library(tpw_testshim SHARED ${TPW_TEST_SHIMS})
  target_link_libraries(tpw_testshim PRIVATE tpw_testshim_game)
  # Older main-app tests exercise import fakes with their original call-log protocol.
  # Keep those fakes isolated once the real bullfrog string methods enter libtpw (cmake/legacy.cmake).
  # An object library too, for the same reason.
  add_library(tpw_legacy OBJECT ${TPW_LEGACY_SOURCES})
  tpw_slice(TARGET tpw_legacy NAME legacy KEEP ${TPW_LEGACY_KEEP})
  target_include_directories(tpw_legacy PUBLIC include)
  target_link_libraries(tpw_legacy PUBLIC ZLIB::ZLIB)
  set(TPW_LEGACY_SHIMS ${TPW_TEST_SHIMS})
  list(FILTER TPW_LEGACY_SHIMS EXCLUDE REGEX "/shim_string_externals\\.cpp$")
  list(FILTER TPW_LEGACY_SHIMS EXCLUDE REGEX "/shim_file_externals\\.cpp$")
  add_library(tpw_legacy_testshim SHARED ${TPW_LEGACY_SHIMS})
  target_link_libraries(tpw_legacy_testshim PRIVATE tpw_legacy)
  target_include_directories(tpw_legacy_testshim PRIVATE include tests)
  target_compile_definitions(tpw_legacy_testshim PRIVATE TPW_LEGACY_STRING_FAKES=1)
endif()

# One library per translation unit under test (tests/unit_<Name>.cpp): the unit's own
# sources (TPW_UNIT_<Name>, from src/) plus the fakes in the unit file and the call log,
# and nothing else, so no other translation can stand in for a fake. A link error names a
# callee that still needs a fake. Test modules pick one with SHIM_LIBRARY (difftest.py).
# The sets live one per file in cmake/units/<Name>.cmake (named by the unit library name, so a new
# unit adds a file there and never edits this one). A unit whose file includes tests/calllog.cpp
# itself says so there with set(TPW_UNIT_<Name>_OWN_CALLLOG ON).
file(GLOB TPW_UNIT_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/cmake/units/*.cmake)
foreach(f ${TPW_UNIT_FILES})
  include(${f})
endforeach()
file(GLOB TPW_UNIT_SHIMS CONFIGURE_DEPENDS tests/unit_*.cpp)
foreach(shim ${TPW_UNIT_SHIMS})
  get_filename_component(stem ${shim} NAME_WE)
  string(REPLACE "unit_" "" unit ${stem})
  if(TPW_UNIT_${unit}_OWN_CALLLOG)
    add_library(tpw_${stem} SHARED ${shim} ${TPW_UNIT_${unit}})
  else()
    add_library(tpw_${stem} SHARED ${shim} tests/calllog.cpp ${TPW_UNIT_${unit}})
  endif()
  target_include_directories(tpw_${stem} PRIVATE include tests)
endforeach()
# Unit w23: the bullfrog library's zlib unpacker inflates with the host's zlib, and the particle library loader's field
# swaps really swap in the test library (they do nothing on a little-endian host), so that the bytes can be compared
# with the original's.
if(TARGET tpw_unit_ParticlesInit)
  target_link_libraries(tpw_unit_ParticlesInit PRIVATE ZLIB::ZLIB)
  target_compile_definitions(tpw_unit_ParticlesInit PRIVATE TPW_SWAP_FILE_WORDS=1)
endif()
# Unit w26a: PAR_LoadLibEmitter's field swaps really swap in the test library too, so that a dropped or misplaced swap shows.
if(TARGET tpw_unit_Particles)
  target_compile_definitions(tpw_unit_Particles PRIVATE TPW_SWAP_FILE_WORDS=1)
endif()
# Unit w168: the Swap library's helpers really swap (the Save library's do not, so that its files compare byte for byte).
if(TARGET tpw_unit_ParticleSwap)
  target_compile_definitions(tpw_unit_ParticleSwap PRIVATE TPW_SWAP_FILE_WORDS=1)
endif()
# Unit v5L44: the ride height map's three byte swaps (src/game/MslSupport.cpp, src/game/online/FS_Online.cpp, src/game/park/TPHField.cpp, src/game/ui/ui_FeatureStatus.cpp) really swap in the test library, as the Mac's do.
if(TARGET tpw_unit_std_exception_what)
  target_compile_definitions(tpw_unit_std_exception_what PRIVATE TPW_SWAP_FILE_WORDS=1)
endif()
# Unit w192: the Swap library's trains save and load really swap (the plain library's do not, so that its files compare byte for byte).
if(TARGET tpw_unit_CoasterTrainsSwap)
  target_compile_definitions(tpw_unit_CoasterTrainsSwap PRIVATE TPW_SWAP_FILE_WORDS=1)
endif()
# Each unit library compiles a copy of its src files with only its kept definitions (cmake/slicer.cmake).
cmake_language(DEFER CALL tpw_slice_unit_sources)
# A host test of the manifest (tests/host_manifest.cpp): no window, no disc; it reads devtools/import_*.py as text when they
# are there. ctest runs it ("manifest").
enable_testing()
add_executable(tpw_manifest_tests tests/host_manifest.cpp)
target_link_libraries(tpw_manifest_tests PRIVATE tpw_assets)
target_compile_definitions(tpw_manifest_tests PRIVATE TPW_DEVTOOLS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/devtools")
add_test(NAME manifest COMMAND tpw_manifest_tests)
# The generator reads the compiled-in manifest back and writes it again: the same bytes, or it fails
# (devtools/make_manifest.py --base). It needs no disc and no hash list.
add_test(NAME manifest_generator
         COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/devtools/make_manifest.py
                 --base ${CMAKE_CURRENT_SOURCE_DIR}/assets/manifest_data.inc --keep-languages --check)
# tables/ and three .inc files of include/ are devtools/gen_game_tables.py's own output: the committed files' SHA-1s are its
# KNOWN_OUTPUT_SHA1, and when a Mac program of the game is at TPW_GAME_PROGRAM (default the CD's own, as
# devtools/import_originals.py writes it next to this repository) the generator runs again and must write the same bytes
# (devtools/check_game_tables.py); the 2.04b3 patch's program, when it is there too, must give the same files.
if(NOT TPW_GAME_PROGRAM AND DEFINED ENV{TPW_GAME_PROGRAM})
  set(TPW_GAME_PROGRAM "$ENV{TPW_GAME_PROGRAM}")
elseif(NOT TPW_GAME_PROGRAM)
  set(TPW_GAME_PROGRAM "${CMAKE_CURRENT_SOURCE_DIR}/../extracted/disc-hfs/Theme Park Data/SimTheme Park")
endif()
add_test(NAME game_tables
         COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/devtools/check_game_tables.py
                 --program-if-present ${TPW_GAME_PROGRAM})
add_test(NAME game_tables_204b3
         COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/devtools/check_game_tables.py --program-if-present
                 "${CMAKE_CURRENT_SOURCE_DIR}/../extracted/SimTPPatch_204b3/Sim Theme Park Patch/patch 2.04b3/SimTheme Park")
endif()   # TPW_BUILD_TESTS

