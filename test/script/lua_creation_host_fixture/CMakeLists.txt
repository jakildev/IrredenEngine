# A hosted creation that passes CODEGEN_SOURCES and takes the whole lit suite,
# so both routes of irreden_lua_creation() are built and run. It exits non-zero
# when a check in main.lua fails or never runs:
#   fleet-run --timeout 120 IRLuaCreationHostFixture
irreden_lua_creation(IRLuaCreationHostFixture
    SCRIPTS
        main.lua
        config.lua
    CODEGEN_SOURCES
        schema.lua
)
