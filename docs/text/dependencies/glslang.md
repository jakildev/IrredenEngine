## Irreden Engine: glslang

### Details:
-   **Found in modules:** IRRender (build-time tool `ir_glsl_to_msl`, Metal backend, or `IRREDEN_SHADER_TRANSLATION_TOOLS`)
-   **Package type:** Static library
-   **Precompiled:** No
-   **Version:** vulkan-sdk-1.4.363.0
-   **License:** BSD-3-Clause, BSD-2-Clause, MIT and Apache-2.0, plus GPL-3.0 with the Bison exception for the generated parser (upstream `LICENSE.txt`). Linked only into a build-time tool; no shipped binary contains it.
-   **Url:** https://github.com/KhronosGroup/glslang
-   **Source:** https://github.com/KhronosGroup/glslang
-   **Docs:** https://github.com/KhronosGroup/glslang#readme

### Used For:
-   Compiling an engine GLSL stage to SPIR-V with OpenGL client semantics, the first half of generating a migrated program's Metal source.

### Build Configuration
-   Fetched at configure time via CMake `FetchContent`, only when `IRREDEN_GRAPHICS_BACKEND` is `METAL`, and built only as a dependency of `ir_glsl_to_msl`.
-   Built without the SPIR-V optimizer, the HLSL front end, the command-line tools and the tests. Generated Metal text depends on this version: a bump is a render and perf change, validated like one.

### Future Use:
