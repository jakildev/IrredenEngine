// The engine include below comes first on purpose: it reaches sol2 before any
// other script header, and sol2 reads its settings at the first include.
#include <irreden/script/ir_script_utils.hpp>

#if !defined(SOL_ALL_SAFETIES_ON) || SOL_ALL_SAFETIES_ON != 1
#error "SOL_ALL_SAFETIES_ON must come from the sol2 target, not from a header"
#endif

static_assert(
    SOL_IS_ON(SOL_ALL_SAFETIES_ON) && SOL_IS_ON(SOL_SAFE_USERTYPE) && SOL_IS_ON(SOL_SAFE_GETTER) &&
        SOL_IS_ON(SOL_SAFE_FUNCTION_CALLS),
    "sol2 must check the type of every value that comes from Lua"
);
