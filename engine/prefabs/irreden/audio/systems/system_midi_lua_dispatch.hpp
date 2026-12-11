#ifndef SYSTEM_MIDI_LUA_DISPATCH_H
#define SYSTEM_MIDI_LUA_DISPATCH_H

#include <irreden/ir_audio.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/audio/components/component_midi_lua_handlers.hpp>

namespace IRSystem {

template <> struct System<MIDI_LUA_DISPATCH> {
    static constexpr Concurrency kConcurrency = Concurrency::MAIN_THREAD;

    void tick(IRComponents::C_MidiLuaHandlers &handlers) {
        handlers.dispatch(IRAudio::midiInputEventsThisFrame());
    }

    static SystemId create() {
        return registerSystem<MIDI_LUA_DISPATCH, IRComponents::C_MidiLuaHandlers>(
            "MidiLuaDispatch"
        );
    }
};

} // namespace IRSystem

#endif /* SYSTEM_MIDI_LUA_DISPATCH_H */
