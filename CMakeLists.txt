cmake_minimum_required(VERSION 3.24)
# CMake and Windows VERSIONINFO support four numeric fields. The human release
# 1.0.8.9 is the R10.10 presentation-only follow-up to the R10.9 loader-lock correction.
project(SCALPELEQ VERSION 1.0.8.9 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# The internal DSP release gates can run without JUCE, graphics, or audio
# drivers. This does not alter the production plugin target.
option(SCALPEL_PORTABLE_TESTS_ONLY "Build only standalone core and DSP release gates" OFF)
if(SCALPEL_PORTABLE_TESTS_ONLY)
  include(cmake/PortableTests.cmake)
  return()
endif()

include(FetchContent)
FetchContent_Declare(
  JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG 8.0.4
  GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(JUCE)

# On Windows, all JUCE image/window rendering uses the loader-safe native
# software route. The independent X-RAY compute path stays editor-owned.
if(WIN32)
  include(cmake/ScalpelWinGraphicsLifetime.cmake)
endif()

# Keep the existing scoped inline numeric label modification: never put
# that child into the global ModalComponentManager, even for a single tick.
# JUCE 8.0.4 Label::showEditor is non-virtual, so the scoped change lives
# at that exact call site and leaves every ordinary label unchanged.
set(_scalpel_label "${juce_SOURCE_DIR}/modules/juce_gui_basics/widgets/juce_Label.cpp")
file(READ "${_scalpel_label}" _scalpel_label_src)
string(REPLACE "\r\n" "\n" _scalpel_label_src "${_scalpel_label_src}")
string(FIND "${_scalpel_label_src}" "scalpel-nonmodal-number-label" _scalpel_label_patched)
if(_scalpel_label_patched EQUAL -1)
  set(_scalpel_label_modal "        enterModalState (false);")
  set(_scalpel_label_exit "        if (deletionChecker != nullptr)\n            exitModalState (0);")
  string(FIND "${_scalpel_label_src}" "${_scalpel_label_modal}" _scalpel_label_modal_found)
  string(FIND "${_scalpel_label_src}" "${_scalpel_label_exit}" _scalpel_label_exit_found)
  if(_scalpel_label_modal_found EQUAL -1 OR _scalpel_label_exit_found EQUAL -1)
    message(FATAL_ERROR "Pinned JUCE Label lifecycle changed; review nonmodal numeric entry")
  endif()
  string(REPLACE "${_scalpel_label_modal}" "        if (getComponentID() != \"scalpel-nonmodal-number-label\")\n            enterModalState (false);" _scalpel_label_src "${_scalpel_label_src}")
  string(REPLACE "${_scalpel_label_exit}" "        if (deletionChecker != nullptr && getComponentID() != \"scalpel-nonmodal-number-label\")\n            exitModalState (0);" _scalpel_label_src "${_scalpel_label_src}")
  file(WRITE "${_scalpel_label}" "${_scalpel_label_src}")
endif()

set(PRISMVST_VST2_SDK_PATH "" CACHE PATH "Path to a licensed Steinberg VST2 SDK include directory")
set(PRISMVST_FORMATS VST3)

if(PRISMVST_VST2_SDK_PATH)
  juce_set_vst2_sdk_path("${PRISMVST_VST2_SDK_PATH}")
  list(APPEND PRISMVST_FORMATS VST)
  message(STATUS "PRISMVST VST2 build enabled: ${PRISMVST_VST2_SDK_PATH}")
else()
  message(STATUS "PRISMVST VST2 build disabled. Set PRISMVST_VST2_SDK_PATH to build PRISMVST.dll")
endif()

juce_add_plugin(PRISMVST
  COMPANY_NAME "Spiral Ether Tech"
  BUNDLE_ID "com.spiraletech.scalpeleq"
  PLUGIN_MANUFACTURER_CODE SpEt
  PLUGIN_CODE ScE1
  FORMATS ${PRISMVST_FORMATS}
  PRODUCT_NAME "SCALPEL +"
  VST3_CATEGORIES Fx Mastering
  COPY_PLUGIN_AFTER_BUILD FALSE
)

option(SCALPEL_POLY_RESEARCH_BUILD "Activate experimental MATRIX in new VST3 instances only" OFF)
if(SCALPEL_POLY_RESEARCH_BUILD)
  target_compile_definitions(PRISMVST PRIVATE SCALPEL_POLY_RESEARCH_BUILD=1)
endif()
# Retain exact public symbol offsets for a future Windows hang dump.
if(MSVC)
  target_compile_options(PRISMVST PRIVATE /Zi)
  target_compile_options(PRISMVST_VST3 PRIVATE /Zi)
  set_target_properties(PRISMVST_VST3 PROPERTIES PDB_NAME "scalpel-r110"
    PDB_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}")
  target_link_options(PRISMVST_VST3 PRIVATE /DEBUG:FULL /OPT:REF /OPT:ICF
    "/MAP:${CMAKE_BINARY_DIR}/scalpel-r110.map")
endif()
juce_generate_juce_header(PRISMVST)
# Pinned upstream artwork used solely by the inherited JUKE renderer. The
# standalone Scalpel UI itself is vector-drawn; binary assets will be promoted
# into Scalpel-owned art after the first reproducible CI baseline.
set(SCALPEL_ART_DIR "${CMAKE_CURRENT_BINARY_DIR}/scalpel-source-art")
file(MAKE_DIRECTORY "${SCALPEL_ART_DIR}")
file(DOWNLOAD
  "https://raw.githubusercontent.com/spiraletech/prismvst/f3a816060520b0c0e87be466ecdb4d2d34f654a8/Assets/OnyxRack/chassis-1.0.3.png"
  "${SCALPEL_ART_DIR}/chassis-1.0.3.png"
  EXPECTED_HASH SHA256=d7fafc0a7c04235cfb77698f1ac843cb5258dd091fa0bbab1450985cd1820342
  STATUS SCALPEL_CHASSIS_STATUS)
list(GET SCALPEL_CHASSIS_STATUS 0 SCALPEL_CHASSIS_ERROR)
if(NOT SCALPEL_CHASSIS_ERROR EQUAL 0)
  message(FATAL_ERROR "Pinned Surgery chassis unavailable: ${SCALPEL_CHASSIS_STATUS}")
endif()

file(DOWNLOAD
  "https://raw.githubusercontent.com/spiraletech/prismvst/f3a816060520b0c0e87be466ecdb4d2d34f654a8/Assets/StormChassis/approved-reference.png"
  "${SCALPEL_ART_DIR}/approved-reference.png"
  EXPECTED_HASH SHA256=966b3b6534c2e2f57d6702df11d3c00053de1ece7df4dac92b2f9c955e788bcb
  STATUS SCALPEL_STORM_STATUS)
list(GET SCALPEL_STORM_STATUS 0 SCALPEL_STORM_ERROR)
if(NOT SCALPEL_STORM_ERROR EQUAL 0)
  message(FATAL_ERROR "Pinned Surgery JUKE reference unavailable: ${SCALPEL_STORM_STATUS}")
endif()
file(GLOB SCALPEL_FORMIDABLE_10842_ASSETS CONFIGURE_DEPENDS
  Assets/Scalpel/Formidable/1.0.8.4.2/*.png)
file(GLOB SCALPEL_FORMIDABLE_1086_ASSETS CONFIGURE_DEPENDS
  Assets/Scalpel/Formidable/1.0.8.6/f1086_*.png)
file(GLOB SCALPEL_BUTTON_UPDATE_ASSETS CONFIGURE_DEPENDS
  Assets/Scalpel/Formidable/1.0.8.7/f1087_*.png)
file(GLOB SCALPEL_AURA_C01_R02_ASSETS CONFIGURE_DEPENDS
  Assets/Scalpel/AuraFoundry/C01_R02/*.png)

juce_add_binary_data(SurgeryRackAssets SOURCES
  "${SCALPEL_ART_DIR}/chassis-1.0.3.png"
  "${SCALPEL_ART_DIR}/approved-reference.png"
  Assets/Scalpel/Formidable/FormidableShell.png
  Assets/Scalpel/Formidable/UnifiedIvoryRelief.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_shell.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_control_deck.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_analyzer.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_band_well.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_page_well.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_plot_glass.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_master_idle.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_master_selected.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_master_hover.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_master_pressed.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_master_disabled.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_tab_idle.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_tab_selected.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_tab_hover.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_tab_pressed.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_band_idle.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_band_selected.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_band_pressed.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_command_idle.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_command_pressed.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_knob_face.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_knob_pointer.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_dropdown_idle.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_dropdown_hover.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_screw.png
  Assets/Scalpel/Formidable/1.0.8.1/f1081_champagne_header.png
  ${SCALPEL_FORMIDABLE_10842_ASSETS}
  ${SCALPEL_FORMIDABLE_1086_ASSETS}
  ${SCALPEL_BUTTON_UPDATE_ASSETS}
  ${SCALPEL_AURA_C01_R02_ASSETS}
  Assets/Scalpel/scalpel-knob.png
  Assets/Scalpel/scalpel-freeze.png
  Assets/Scalpel/scalpel-heatmap.png)
target_link_libraries(PRISMVST PRIVATE SurgeryRackAssets)

target_sources(PRISMVST PRIVATE
  Source/PluginProcessor.cpp
  Source/SurgeryWeatherAnalysis.cpp
  Source/PluginProcessor.h
  Source/PluginEditor.cpp
  Source/PluginEditor.h
  Source/RootsEditor.cpp
  Source/RootsEditor.h
  Source/ScalpelMercuryField.h
  Source/ScalpelBlackBlood.h
  Source/ScalpelFluid3D.h
  Source/ScalpelFluid3D.cpp
  Source/ScalpelXRayChroma.h
  Source/RootsAudioEngine.h
)

target_compile_definitions(PRISMVST PUBLIC
  SCALPEL_LIFECYCLE_TRACE=1
  SCALPEL_RELEASE_VERSION="1.0.8.9"
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
)

if(WIN32)
  # Compute shaders are compiled from embedded HLSL when X-RAY is activated.
  # D3D11 resources belong to the editor, never to the real-time DSP thread.
  target_link_libraries(PRISMVST PRIVATE d3d11 dxgi d3dcompiler)
endif()

target_link_libraries(PRISMVST PRIVATE
  juce::juce_audio_utils
  juce::juce_dsp
  PUBLIC
  juce::juce_recommended_config_flags
  juce::juce_recommended_lto_flags
  juce::juce_recommended_warning_flags
)

option(PRISMVST_BUILD_TESTS "Build DSP smoke tests" ON)
if(PRISMVST_BUILD_TESTS)
  add_executable(scalpel_visual2_native_smoke Tests/ScalpelVisual2NativeSmoke.cpp)
  target_include_directories(scalpel_visual2_native_smoke PRIVATE Source)
  add_test(NAME scalpel_visual2_native_smoke COMMAND scalpel_visual2_native_smoke)
  add_executable(scalpel_visual2_reactive_smoke Tests/ScalpelVisual2ReactiveSmoke.cpp)
  target_include_directories(scalpel_visual2_reactive_smoke PRIVATE Source)
  add_test(NAME scalpel_visual2_reactive_smoke COMMAND scalpel_visual2_reactive_smoke)
  add_executable(scalpel_cloud_r15_tests Tests/ScalpelCloudMembraneR15Tests.cpp)
  target_include_directories(scalpel_cloud_r15_tests PRIVATE Source)
  target_compile_features(scalpel_cloud_r15_tests PRIVATE cxx_std_20)
  add_test(NAME scalpel_cloud_r15_shadowless COMMAND scalpel_cloud_r15_tests)
  add_executable(scalpel_omnis_tests Tests/ScalpelOmnisTests.cpp)
  add_test(NAME scalpel_omnis COMMAND scalpel_omnis_tests)
  add_executable(scalpel_aura_motion_tests Tests/ScalpelAuraMotionTests.cpp)
  target_compile_features(scalpel_aura_motion_tests PRIVATE cxx_std_20)
  add_test(NAME scalpel_aura_motion COMMAND scalpel_aura_motion_tests)
  add_executable(scalpel_db_axis_tests Tests/ScalpelDbAxisTests.cpp Source/ScalpelDbScale.h)
  target_compile_features(scalpel_db_axis_tests PRIVATE cxx_std_20)
  add_test(NAME scalpel_db_axis_calibration COMMAND scalpel_db_axis_tests)
  add_executable(scalpel_analyzer_health_tests Tests/ScalpelAnalyzerHealthTests.cpp Source/ScalpelAnalyzerHealth.h)
  target_compile_features(scalpel_analyzer_health_tests PRIVATE cxx_std_20)
  add_test(NAME scalpel_floor01_analyzer_health COMMAND scalpel_analyzer_health_tests)
  add_executable(scalpel_loudness_tests Tests/ScalpelLoudnessTests.cpp Source/ScalpelLoudness.h)
  target_compile_features(scalpel_loudness_tests PRIVATE cxx_std_20)
  add_test(NAME scalpel_pga_loudness_windows COMMAND scalpel_loudness_tests)
  add_executable(scalpel_trinity_tests Tests/ScalpelTrinityTests.cpp)
  target_compile_features(scalpel_trinity_tests PRIVATE cxx_std_20)
  add_test(NAME scalpel_pga_trinity_isolation COMMAND scalpel_trinity_tests)
  add_executable(scalpel_track_r09_tests Tests/ScalpelTrackR09Tests.cpp)
  target_compile_features(scalpel_track_r09_tests PRIVATE cxx_std_20)
  add_test(NAME scalpel_track_r09_native_route COMMAND scalpel_track_r09_tests)
  add_executable(scalpel_track_r10_tests Tests/ScalpelTrackR10Tests.cpp)
  target_compile_features(scalpel_track_r10_tests PRIVATE cxx_std_20)
  add_test(NAME scalpel_track_r10_adaptive_route COMMAND scalpel_track_r10_tests)
  find_package(Threads REQUIRED)
  add_executable(scalpel_track_r11_worker_tests Tests/ScalpelTrackR11WorkerTests.cpp)
  target_compile_features(scalpel_track_r11_worker_tests PRIVATE cxx_std_20)
  target_link_libraries(scalpel_track_r11_worker_tests PRIVATE Threads::Threads)
  add_test(NAME scalpel_track_r11_live_worker COMMAND scalpel_track_r11_worker_tests)
  add_executable(scalpel_track_r14_tests Tests/ScalpelTrackR14Tests.cpp)
  target_compile_features(scalpel_track_r14_tests PRIVATE cxx_std_20)
  add_test(NAME scalpel_track_r14_sub_bass_range COMMAND scalpel_track_r14_tests)
  add_executable(scalpel_under_curve_tests Tests/ScalpelUnderCurveTests.cpp Source/RootsSpectrumColours.h)
  target_compile_features(scalpel_under_curve_tests PRIVATE cxx_std_20)
  add_test(NAME scalpel_xray_under_curve_mask COMMAND scalpel_under_curve_tests)
  add_executable(scalpel_mercury_tests Tests/ScalpelMercuryTests.cpp Source/ScalpelMercuryField.h)
  target_compile_features(scalpel_mercury_tests PRIVATE cxx_std_20)
  add_test(NAME scalpel_xray_liquid_surface COMMAND scalpel_mercury_tests)
  add_executable(scalpel_black_blood_tests Tests/ScalpelBlackBloodTests.cpp Source/ScalpelBlackBlood.h)
  target_compile_features(scalpel_black_blood_tests PRIVATE cxx_std_20)
  add_test(NAME scalpel_black_blood_convergence COMMAND scalpel_black_blood_tests)
  add_executable(scalpel_chroma_tests Tests/ScalpelChromaTests.cpp Source/ScalpelXRayChroma.h)
  target_compile_features(scalpel_chroma_tests PRIVATE cxx_std_20)
  add_test(NAME scalpel_xray_pitch_class_mapping COMMAND scalpel_chroma_tests)
  add_executable(scalpel_color_tests Tests/ScalpelColorTests.cpp Source/SurgeryOnyx.h)
  target_compile_features(scalpel_color_tests PRIVATE cxx_std_20)
  add_test(NAME scalpel_color_five_knob_dsp COMMAND scalpel_color_tests)
  add_executable(scalpel_territory_gain_tests Tests/ScalpelTerritoryGainTests.cpp)
  target_compile_features(scalpel_territory_gain_tests PRIVATE cxx_std_20)
  add_test(NAME scalpel_whole_band_level COMMAND scalpel_territory_gain_tests)
  add_executable(excalibur_poly_matrix_tests Tests/ExcaliburPolyMatrixTests.cpp)
  add_test(NAME excalibur_poly_matrix COMMAND excalibur_poly_matrix_tests)
  add_executable(scalpel_decay_mute_tests Tests/ScalpelDecayMuteTests.cpp)
  target_compile_features(scalpel_decay_mute_tests PRIVATE cxx_std_20)
  add_test(NAME scalpel_decay_mute COMMAND scalpel_decay_mute_tests)
  add_executable(scalpel_matrix_dynamics_tests Tests/ScalpelMatrixDynamicsTests.cpp)
  target_compile_features(scalpel_matrix_dynamics_tests PRIVATE cxx_std_20)
  add_test(NAME scalpel_matrix_dynamics COMMAND scalpel_matrix_dynamics_tests)
  add_executable(scalpel_band_tests Tests/ScalpelBandTests.cpp Source/RootsAudioEngine.h)
  target_compile_features(scalpel_band_tests PRIVATE cxx_std_20)
  add_test(NAME scalpel_phase_limit_band_processing COMMAND scalpel_band_tests)
  add_executable(surgery_onyx_study Tests/OnyxStudy.cpp)
  target_compile_features(surgery_onyx_study PRIVATE cxx_std_20)
  add_test(NAME surgery_onyx_character_regression COMMAND surgery_onyx_study)
  enable_testing()
  configure_file("${juce_SOURCE_DIR}/examples/Assets/singing.ogg" "${CMAKE_BINARY_DIR}/surgery-test-music.ogg" COPYONLY)
  juce_add_console_app(prismvst_tests PRODUCT_NAME "PRISMVST Tests")
  target_sources(prismvst_tests PRIVATE
    Tests/ProcessorTests.cpp
    Tests/QualityTests.cpp
    Tests/SurgeryWeatherTests.cpp
    Tests/SurgeryWeatherFieldTests.cpp
    Tests/SurgeryStormChassisTests.cpp
    Tests/AllocationProbe.cpp
    Source/PluginProcessor.cpp
    Source/SurgeryWeatherAnalysis.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/RootsEditor.cpp
    Source/RootsEditor.h
    Source/ScalpelFluid3D.h
    Source/ScalpelFluid3D.cpp
    Source/RootsAudioEngine.h
    Source/SurgeryCarveEngine.h
    Source/SurgeryLookAndFeel.h
  )
  juce_generate_juce_header(prismvst_tests)
  target_link_libraries(prismvst_tests PRIVATE SurgeryRackAssets)
  target_compile_definitions(prismvst_tests PRIVATE
    SCALPEL_RELEASE_VERSION="1.0.8.9"
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
  )
  target_link_libraries(prismvst_tests PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
  )
  if(WIN32)
    target_link_libraries(prismvst_tests PRIVATE d3d11 dxgi d3dcompiler)
    target_compile_definitions(prismvst_tests PRIVATE JUCE_PLUGINHOST_VST3=1)
    if(SCALPEL_POLY_RESEARCH_BUILD)
      add_test(NAME scalpel_vst3_native_capture COMMAND prismvst_tests --capture-vst3 $<TARGET_FILE:PRISMVST_VST3> --poly)
    else()
      add_test(NAME scalpel_vst3_native_capture COMMAND prismvst_tests --capture-vst3 $<TARGET_FILE:PRISMVST_VST3>)
    endif()
    set_tests_properties(scalpel_vst3_native_capture PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE)
    add_test(NAME scalpel_vst3_host_editor_lifecycle COMMAND prismvst_tests --host-editor-lifecycle $<TARGET_FILE:PRISMVST_VST3>)
    set_tests_properties(scalpel_vst3_host_editor_lifecycle PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
    add_test(NAME scalpel_vst3_module_unload_reload COMMAND prismvst_tests --module-unload $<TARGET_FILE:PRISMVST_VST3>)
    set_tests_properties(scalpel_vst3_module_unload_reload PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    if(SCALPEL_POLY_RESEARCH_BUILD)
      add_test(NAME scalpel_poly_hosted_audio COMMAND prismvst_tests --poly-host $<TARGET_FILE:PRISMVST_VST3>)
      set_tests_properties(scalpel_poly_hosted_audio PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
    endif()
  endif()
  if(MSVC)
    target_link_options(prismvst_tests PRIVATE /STACK:8388608)
  endif()
  add_test(NAME prismvst_tests COMMAND prismvst_tests)
  add_test(NAME scalpel_seamless_native COMMAND prismvst_tests --seamless)
  set_tests_properties(scalpel_seamless_native PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
  add_test(NAME scalpel_dimensions_native COMMAND prismvst_tests --dimensions)
  set_tests_properties(scalpel_dimensions_native PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
  add_test(NAME scalpel_omnis_rails_native COMMAND prismvst_tests --omnis-rails)
  add_test(NAME scalpel_omnis_native COMMAND prismvst_tests --omnis)
  set_tests_properties(scalpel_omnis_native PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
  add_test(NAME scalpel_aura_c01_native COMMAND prismvst_tests --aura-c01)
  set_tests_properties(scalpel_aura_c01_native PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
  add_test(NAME surgery_weather_calibration COMMAND prismvst_tests --weather-calibration)
  add_test(NAME surgery_weather_field COMMAND prismvst_tests --weather-field)
  # The legacy Surgery JUKE river renderer is no longer displayed by Scalpel.
  # Its historical diagnostic remains callable with --storm-chassis but is
  # excluded from Scalpel's active visual release regression suite.
  # Independent native C++20 ROOTS core; deliberately not linked into v1.2 DSP.
  add_executable(prism_roots_tests Tests/RootsCoreTests.cpp Source/PrismRootsCore.h)
  target_compile_features(prism_roots_tests PRIVATE cxx_std_20)
  add_test(NAME prism_roots_four_proofs COMMAND prism_roots_tests)
  add_executable(prism_lab_analyzer_tests Tests/PrismLabAnalyzerTests.cpp Source/PrismLabAnalyzer.h)
  target_compile_features(prism_lab_analyzer_tests PRIVATE cxx_std_20)
  add_test(NAME prism_lab_analyzer_four_proofs COMMAND prism_lab_analyzer_tests)
  add_executable(prism_roots_realtime_tests Tests/RootsRealtimeTests.cpp Source/RootsAudioEngine.h)
  target_compile_features(prism_roots_realtime_tests PRIVATE cxx_std_20)
  add_test(NAME prism_roots_realtime_four_proofs COMMAND prism_roots_realtime_tests)
  add_executable(prism_roots_ui_spectrum_tests Tests/RootsUiSpectrumTests.cpp Source/RootsSpectrumColours.h)
  target_compile_features(prism_roots_ui_spectrum_tests PRIVATE cxx_std_20)
  add_test(NAME prism_roots_ui_spectrum_four_proofs COMMAND prism_roots_ui_spectrum_tests)
  add_executable(prism_roots_parent_controls_tests Tests/RootsParentControlsTests.cpp Source/RootsAudioEngine.h)
  target_compile_features(prism_roots_parent_controls_tests PRIVATE cxx_std_20)
  add_test(NAME prism_roots_parent_controls_four_proofs COMMAND prism_roots_parent_controls_tests)
  add_executable(surgery_carve_tests Tests/SurgeryCarveTests.cpp Source/SurgeryCarveEngine.h)
  target_compile_features(surgery_carve_tests PRIVATE cxx_std_20)
  add_test(NAME surgery_carve_four_proofs COMMAND surgery_carve_tests)
  add_executable(surgery_sonar_tests Tests/SurgerySonarTests.cpp Source/SurgerySonar.h)
  target_compile_features(surgery_sonar_tests PRIVATE cxx_std_20)
  add_test(NAME surgery_sonar_four_proofs COMMAND surgery_sonar_tests)
  add_executable(surgery_header_layout_tests Tests/SurgeryHeaderLayoutTests.cpp Source/SurgeryHeaderLayout.h)
  target_compile_features(surgery_header_layout_tests PRIVATE cxx_std_20)
  add_test(NAME surgery_header_layout_proofs COMMAND surgery_header_layout_tests)
  add_executable(surgery_node_focus_tests Tests/SurgeryNodeFocusTests.cpp Source/SurgeryNodeFocus.h)
  target_compile_features(surgery_node_focus_tests PRIVATE cxx_std_20)
  add_test(NAME surgery_node_focus_proofs COMMAND surgery_node_focus_tests)
  add_executable(surgery_root_routing_tests Tests/SurgeryRootRoutingTests.cpp Source/RootsAudioEngine.h Source/SurgeryCarveEngine.h)
  target_compile_features(surgery_root_routing_tests PRIVATE cxx_std_20)
  add_test(NAME surgery_root_routing_proofs COMMAND surgery_root_routing_tests)
  add_executable(surgery_response_tests Tests/SurgeryResponseTests.cpp Source/SurgeryResponse.h)
  target_compile_features(surgery_response_tests PRIVATE cxx_std_20)
  add_test(NAME surgery_response_proofs COMMAND surgery_response_tests)
  add_executable(surgery_analysis_tests Tests/SurgeryAnalysisTests.cpp Source/SurgeryAnalysis.h)
  target_compile_features(surgery_analysis_tests PRIVATE cxx_std_20)
  add_test(NAME surgery_analysis_proofs COMMAND surgery_analysis_tests)
  add_executable(surgery_precision_tests Tests/SurgeryPrecisionTests.cpp Source/SurgeryPrecision.h)
  target_compile_features(surgery_precision_tests PRIVATE cxx_std_20)
  add_test(NAME surgery_precision_controls COMMAND surgery_precision_tests)
  add_executable(surgery_dual_knob_tests Tests/SurgeryDualKnobDSPTests.cpp)
  target_compile_features(surgery_dual_knob_tests PRIVATE cxx_std_20)
  add_test(NAME surgery_dual_knob_calibration COMMAND surgery_dual_knob_tests)
  add_executable(surgery_spectrogram_tests Tests/SurgerySpectrogramTests.cpp Source/SurgerySpectrogram.h)
  target_compile_features(surgery_spectrogram_tests PRIVATE cxx_std_20)
  add_test(NAME surgery_spectrogram_spsc COMMAND surgery_spectrogram_tests)
  add_executable(surgery_spectrum_fill_tests Tests/SurgerySpectrumFillTests.cpp Source/SurgerySpectrumFill.h)
  target_compile_features(surgery_spectrum_fill_tests PRIVATE cxx_std_20)
  add_test(NAME surgery_spectrum_fill_decay COMMAND surgery_spectrum_fill_tests)
  add_executable(surgery_spectral_colour_tests Tests/SurgerySpectralColoursTests.cpp Source/SurgerySpectralColours.h)
  target_compile_features(surgery_spectral_colour_tests PRIVATE cxx_std_20)
  add_test(NAME surgery_spectral_colour_mapping COMMAND surgery_spectral_colour_tests)
endif()

# Preserve assertion-based inherited checks in Release configurations and add
# the 1.0.7.8 sound-engine and magnetic relationship gates.
if(PRISMVST_BUILD_TESTS)
  get_property(scalpelTargets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
  foreach(target IN LISTS scalpelTargets)
    if(target MATCHES "(_tests$|_study$)")
      if(MSVC)
        target_compile_options(${target} PRIVATE /UNDEBUG)
      else()
        target_compile_options(${target} PRIVATE -UNDEBUG)
      endif()
    endif()
  endforeach()
  add_executable(scalpel_removal_domain_tests Tests/ScalpelRemovalDomainTests.cpp)
  add_test(NAME scalpel_removal_domain_isolation COMMAND scalpel_removal_domain_tests)
  add_executable(scalpel_band_model_tests Tests/ScalpelBandModelTests.cpp)
  add_test(NAME scalpel_magnetic_band_model COMMAND scalpel_band_model_tests)
  add_executable(excalibur_r05_tests Tests/ExcaliburR05Tests.cpp)
  add_test(NAME excalibur_r05_dynamics_magnets COMMAND excalibur_r05_tests)
  add_executable(excalibur_r10_shapes_tests Tests/ExcaliburR10ShapesTests.cpp)
  add_test(NAME excalibur_r10_filter_shapes COMMAND excalibur_r10_shapes_tests)
  add_executable(scalpel_realtime_kill_diagnostic Tests/ScalpelRealtimeKillTests.cpp)
  target_compile_features(scalpel_realtime_kill_diagnostic PRIVATE cxx_std_20)
  add_test(NAME scalpel_realtime_kill_diagnostic COMMAND scalpel_realtime_kill_diagnostic)
  add_executable(scalpel_bandstop_transition_tests Tests/ScalpelBandStopTransitionTests.cpp)
  add_test(NAME scalpel_experimental_crossfade_transition COMMAND scalpel_bandstop_transition_tests)
  add_executable(scalpel_bandstop_performance_tests Tests/ScalpelBandStopPerformanceTests.cpp)
  add_test(NAME scalpel_worst_case_realtime_budget COMMAND scalpel_bandstop_performance_tests)
  add_executable(scalpel_spectral_gate Tests/ScalpelSpectralGateTests.cpp)
  add_test(NAME scalpel_spectral_release_gate COMMAND scalpel_spectral_gate ${CMAKE_CURRENT_BINARY_DIR}/spectral-gate.csv)
  add_executable(scalpel_bandstop_experiment Tests/ScalpelBandStopExperiment.cpp)
  add_test(NAME scalpel_experimental_audio_safety_gate COMMAND scalpel_bandstop_experiment ${CMAKE_CURRENT_BINARY_DIR})
  add_executable(scalpel_candidate_measured Tests/ScalpelBandStopMeasuredTests.cpp)
  add_test(NAME scalpel_candidate_steady_sine_measurements COMMAND scalpel_candidate_measured ${CMAKE_CURRENT_BINARY_DIR}/candidate-measured.csv)
  set_tests_properties(scalpel_spectral_release_gate scalpel_experimental_audio_safety_gate
    PROPERTIES LABELS "release_gate" TIMEOUT 180)
endif()




