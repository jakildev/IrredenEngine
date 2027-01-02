// Never compiled: the option_help session gives this text to the option scan.
#include <irreden/ir_engine.hpp>

void registerArgs() {
    IRArgs::Parser &args = IREngine::args();
    args.enumValue(
        "--scale-mode",
        "Scaling scene: events-all (every collider listens) | events-movers (only movers "
        "listen) | maintenance (measure collider teardown and response scratch)",
        modeNames,
        modeNames[0]
    );
    args.integer("--plain-count", "An option the launcher holds no status line for", 1);
}
