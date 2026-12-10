## Irreden Engine: LuaJIT

### Details:
-   **Found in modules:** IRScript
-   **Package type:** Static library
-   **Precompiled:** No
-   **Version:** commit `96f7b29` (upstream `v2.1`)
-   **License:** MIT
-   **Url:** https://luajit.org/
-   **Source:** https://github.com/LuaJIT/LuaJIT
-   **Docs:** https://luajit.org/extensions.html

### Used For:
-   Lua 5.1 scripting runtime with LuaJIT 2.1 extensions and FFI
-   Entity creation and game logic in creations, bound to C++ through sol2

### Build Configuration
-   Fetched at configure time via CMake `FetchContent` from `engine/script/third_party/luajit/`.
-   Built from source with LuaJIT's own Makefile (`BUILDMODE=static`); the wrapper imports `libluajit.a` as the `lua` target.
-   LuaJIT 2.1 has no release tags, so the default is a pinned commit on the `v2.1` branch.
-   Override at configure time via `-DIR_LUAJIT_GIT_REF=<commit-branch-or-tag>`.

### Future Use:
-   Configuration files
-   User defined systems
