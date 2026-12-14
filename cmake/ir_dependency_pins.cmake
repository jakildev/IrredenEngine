# Third-party dependency pins have one home. Change a row and its page under
# docs/text/dependencies/ together; scripts/lint_dependency_pins.py checks both.
# Fetch declarations include this file directly so standalone module builds see
# the same values as the engine root.
# Branch names can change beneath an existing build directory during reconfigure.
# Full commits omit GIT_SHALLOW because shallow fetches cannot reliably resolve them.

set(IR_PIN_RTAUDIO_URL https://github.com/thestk/rtaudio/archive/8dff74cc3f4056f1c147aec85fc95272a1792486.tar.gz)
set(IR_PIN_RTAUDIO_URL_HASH SHA256=e5f77928e1890e7523fa771e90619079de362428550e1f145e057273c29d9baf)
set(IR_PIN_RTMIDI_URL https://github.com/thestk/rtmidi/archive/00d855f31fbaeb196da2c0a3507d92f0d6051efb.tar.gz)
set(IR_PIN_RTMIDI_URL_HASH SHA256=62f627ff79a19e1acc9717045a48f6d8f525ce5313c10cfc0896b464e4f5a17b)
set(IR_PIN_MINIAUDIO_REPOSITORY https://github.com/mackron/miniaudio.git)
set(IR_PIN_MINIAUDIO_TAG 0.11.25)

set(IR_PIN_FMT_REPOSITORY https://github.com/fmtlib/fmt.git)
set(IR_PIN_FMT_TAG 11.2.0)
set(IR_PIN_SPDLOG_REPOSITORY https://github.com/gabime/spdlog)
set(IR_PIN_SPDLOG_TAG v1.15.3)
set(IR_PIN_EASY_PROFILER_REPOSITORY https://github.com/yse/easy_profiler)
set(IR_PIN_EASY_PROFILER_TAG v2.1.0)

set(IR_PIN_ENKITS_REPOSITORY https://github.com/dougbinks/enkiTS.git)
set(IR_PIN_ENKITS_URL https://github.com/dougbinks/enkiTS/archive/0289cf6ffce86697e1f46cb4eeca1c946bffec71.tar.gz)
set(IR_PIN_ENKITS_URL_HASH SHA256=c1bcf45e359d2097045d43efa68084b8e0e2d8dc6bfeec532099cc4569e79fb4)
set(IR_PIN_GLFW_REPOSITORY https://github.com/glfw/glfw)
set(IR_PIN_GLFW_TAG 3.5.1)
set(IR_PIN_CATCH2_REPOSITORY https://github.com/catchorg/Catch2.git)
set(IR_PIN_CATCH2_TAG v3.7.1)
set(IR_PIN_GLM_REPOSITORY https://github.com/g-truc/glm)
set(IR_PIN_GLM_TAG 6f14f4792a0cde5d0cf2c910506724d61cb95834)
set(IR_PIN_SOL2_REPOSITORY https://github.com/ThePhD/sol2.git)
set(IR_PIN_SOL2_TAG c1f95a773c6f8f4fde8ca3efe872e7286afe4444)
set(IR_PIN_LUAJIT_REPOSITORY https://github.com/LuaJIT/LuaJIT.git)
set(IR_PIN_LUAJIT_TAG 96f7b297326e9fd454b7186c6858b2773f94a0dc)
set(IR_PIN_STB_REPOSITORY https://github.com/nothings/stb/)
set(IR_PIN_STB_TAG 6b5799bae8a1fe3792691ef4b72ae26434c3e799)
set(IR_PIN_GLSLANG_REPOSITORY https://github.com/KhronosGroup/glslang.git)
set(IR_PIN_GLSLANG_TAG vulkan-sdk-1.4.363.0)
set(IR_PIN_SPIRV_CROSS_REPOSITORY https://github.com/KhronosGroup/SPIRV-Cross.git)
set(IR_PIN_SPIRV_CROSS_TAG vulkan-sdk-1.4.363.0)
set(IR_PIN_GOOGLETEST_REPOSITORY https://github.com/google/googletest.git)
set(IR_PIN_GOOGLETEST_TAG a46a6012a133c7c0929fdae55b321c2fe65f3c5f)

set(IR_VENDORED_METAL_CPP_SOURCE https://developer.apple.com/metal/cpp/)
set(IR_VENDORED_METAL_CPP_VERSION 367.4.1)
set(IR_VENDORED_GLAD_SOURCE https://glad.dav1d.de/)
set(IR_VENDORED_GLAD_VERSION "generator 0.1.35, API gl 4.6 core")
set(IR_VENDORED_GLCOREARB_SOURCE https://registry.khronos.org/OpenGL/api/GL/glcorearb.h)
set(IR_VENDORED_GLCOREARB_VERSION 27684)
