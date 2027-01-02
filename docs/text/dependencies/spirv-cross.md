## Irreden Engine: SPIRV-Cross

### Details:
-   **Found in modules:** IRRender (build-time tool `ir_glsl_to_msl`, Metal backend, or `IRREDEN_SHADER_TRANSLATION_TOOLS`)
-   **Package type:** Static library
-   **Precompiled:** No
-   **Version:** vulkan-sdk-1.4.363.0
-   **License:** Apache-2.0 or MIT
-   **Url:** https://github.com/KhronosGroup/SPIRV-Cross
-   **Source:** https://github.com/KhronosGroup/SPIRV-Cross
-   **Docs:** https://github.com/KhronosGroup/SPIRV-Cross#readme

### Used For:
-   Translating the SPIR-V of an engine GLSL stage to Metal Shading Language, the second half of generating a migrated program's Metal source.

### Build Configuration
-   Fetched at configure time via CMake `FetchContent`, only when `IRREDEN_GRAPHICS_BACKEND` is `METAL`, and built only as a dependency of `ir_glsl_to_msl`.
-   Only the core, GLSL and MSL libraries are built. Generated Metal text depends on this version: a bump is a render and perf change, validated like one.

### Future Use:
