add_library(IrredenEngineAudio STATIC
    src/ir_audio.cpp
    src/audio_manager.cpp
    src/audio_playback.cpp
    src/midi_clock.cpp
    src/midi_in.cpp
    src/midi_out.cpp
    src/audio.cpp
    src/synthetic_capture_source.cpp
)

target_compile_options(
    IrredenEngineAudio
    PUBLIC
    -O3
)

# RtAudio
set(RTAUDIO_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(RTAUDIO_BUILD_MODULES OFF CACHE BOOL "" FORCE)
# Pin macOS to CoreAudio only — upstream rtaudio would otherwise probe for
# brew-installed Pulse/Jack and pull them in. Linux/Windows use upstream's
# own autodetect defaults.
if(IR_isDarwin)
    set(RTAUDIO_API_CORE ON CACHE BOOL "" FORCE)
    set(RTAUDIO_API_JACK OFF CACHE BOOL "" FORCE)
    set(RTAUDIO_API_PULSE OFF CACHE BOOL "" FORCE)
    set(RTAUDIO_API_ALSA OFF CACHE BOOL "" FORCE)
    set(RTAUDIO_API_OSS OFF CACHE BOOL "" FORCE)
endif()

# Upstream declares this without FORCE and adds the target unguarded, so the
# stock name "uninstall" collides with glfw's uninstall target.
set(RTAUDIO_TARGETNAME_UNINSTALL RtAudioUninstall CACHE STRING "" FORCE)

# RtAudio and RtMidi pin full upstream commits past their latest release tags
# (RtMidi's CoreMIDI client-init exception fix is in no tagged release), each
# through a hash-checked archive. An archive re-extracts the source directory
# whenever the declaration changes; a GIT_TAG pin would instead run the update
# step on an existing, possibly dirty checkout. DOWNLOAD_EXTRACT_TIMESTAMP
# FALSE stamps extracted sources with the extraction time, so objects built
# from a previous revision recompile.
FetchContent_Declare(
    rtaudio
    URL https://github.com/thestk/rtaudio/archive/8dff74cc3f4056f1c147aec85fc95272a1792486.tar.gz
    URL_HASH SHA256=e5f77928e1890e7523fa771e90619079de362428550e1f145e057273c29d9baf
    DOWNLOAD_EXTRACT_TIMESTAMP FALSE
    EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(rtaudio)
# Without UNICODE defined, RtAudio's CoreAudio backend fills DeviceInfo::name
# via CFStringGetSystemEncoding() (MacRoman) instead of UTF-8, so a device
# name with a curly apostrophe encodes as a lone high byte that breaks every
# downstream UTF-8 consumer of the logged name.
if(IR_isDarwin)
    target_compile_definitions(rtaudio PRIVATE UNICODE)
endif()
target_link_libraries(IrredenEngineAudio PUBLIC rtaudio)
target_include_directories(IrredenEngineAudio PRIVATE
    ${rtaudio_SOURCE_DIR}
)

IR_copyDLL(IrredenEngineAudio rtaudio)

# RtMidi
set(RTMIDI_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(RTMIDI_BUILD_MODULES OFF CACHE BOOL "" FORCE)
if(IR_isDarwin)
    set(RTMIDI_API_CORE ON CACHE BOOL "" FORCE)
    set(RTMIDI_API_JACK OFF CACHE BOOL "" FORCE)
    set(RTMIDI_API_ALSA OFF CACHE BOOL "" FORCE)
endif()

FetchContent_Declare(
    rtmidi
    URL https://github.com/thestk/rtmidi/archive/00d855f31fbaeb196da2c0a3507d92f0d6051efb.tar.gz
    URL_HASH SHA256=62f627ff79a19e1acc9717045a48f6d8f525ce5313c10cfc0896b464e4f5a17b
    DOWNLOAD_EXTRACT_TIMESTAMP FALSE
    EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(rtmidi)
target_link_libraries(
    IrredenEngineAudio PUBLIC
    rtaudio
    rtmidi
    IrredenEngineProfile
    IrredenEngineEntity
    IrredenEngineMath
)
target_include_directories(IrredenEngineAudio PRIVATE
    ${rtmidi_SOURCE_DIR}
)

target_include_directories(
    IrredenEngineAudio PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/engine/assets
)

IR_copyDLL(IrredenEngineAudio rtmidi)

# miniaudio — single-header, public-domain file playback (the engine API:
# device init + audio thread + decoding + mixing + sound groups + listener +
# fades). Header-only: no library to build, just an include path. The
# MINIAUDIO_IMPLEMENTATION TU is src/audio_playback.cpp.
FetchContent_Declare(
    miniaudio
    GIT_REPOSITORY https://github.com/mackron/miniaudio.git
    GIT_TAG 0.11.25
    GIT_SHALLOW TRUE
    EXCLUDE_FROM_ALL
)
# We consume miniaudio as a single header (MINIAUDIO_IMPLEMENTATION lives in
# src/audio_playback.cpp), so none of its CMake targets are linked, and
# EXCLUDE_FROM_ALL keeps them out of `all`. Built anyway, its extras/nodes/*
# libraries (ma_reverb_node, …) fail to link on macOS arm64 and its
# miniaudio_libvorbis DLL fails on MinGW when MSYS2's libvorbis is installed
# — both reference ma_* core symbols without linking them.
set(MINIAUDIO_NO_EXTRA_NODES ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(miniaudio)
target_include_directories(IrredenEngineAudio PRIVATE ${miniaudio_SOURCE_DIR})

# Playback backend link deps. miniaudio dlopen's ALSA on Linux (no -lasound),
# uses WASAPI via the system on Windows (no extra link), and needs the
# CoreAudio frameworks on macOS.
if(IR_isDarwin)
    target_link_libraries(IrredenEngineAudio PUBLIC
        "-framework CoreAudio"
        "-framework AudioToolbox"
        "-framework CoreFoundation"
    )
elseif(UNIX)
    target_link_libraries(IrredenEngineAudio PUBLIC pthread m ${CMAKE_DL_LIBS})
endif()

if(WIN32)
    # timeBeginPeriod / timeEndPeriod for the MIDI clock thread's wait quantum.
    target_link_libraries(IrredenEngineAudio PUBLIC winmm)
endif()
