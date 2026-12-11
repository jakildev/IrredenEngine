#ifndef COMPONENT_MIDI_LUA_HANDLERS_H
#define COMPONENT_MIDI_LUA_HANDLERS_H

#include <irreden/ir_profile.hpp>
#include <irreden/audio/components/component_midi_message.hpp>
#include <irreden/audio/midi_input_frame_buffer.hpp>

#include <sol/sol.hpp>

#include <cstddef>
#include <algorithm>
#include <vector>

namespace IRComponents {

struct C_MidiLuaHandlers {
    struct HandlerEntry {
        int id_;
        IRAudio::MidiChannel channel_;
        sol::protected_function fn_;
    };

    std::vector<HandlerEntry> noteOn_;
    std::vector<HandlerEntry> noteOff_;
    std::vector<HandlerEntry> cc_;
    int nextId_ = 1;

    int addNoteOn(IRAudio::MidiChannel channel, sol::protected_function fn) {
        return add(noteOn_, channel, std::move(fn));
    }

    int addNoteOff(IRAudio::MidiChannel channel, sol::protected_function fn) {
        return add(noteOff_, channel, std::move(fn));
    }

    int addCC(IRAudio::MidiChannel channel, sol::protected_function fn) {
        return add(cc_, channel, std::move(fn));
    }

    void remove(int handlerId) {
        forEachVector([handlerId](std::vector<HandlerEntry> &handlers) {
            for (HandlerEntry &handler : handlers) {
                if (handler.id_ == handlerId) {
                    handler.id_ = kRemovedId;
                }
            }
        });
        compactUnlessDispatching();
    }

    void dispatch(const std::vector<IRAudio::MidiInputEvent> &events) {
        ++dispatchDepth_;
        const std::size_t noteOnCount = noteOn_.size();
        const std::size_t noteOffCount = noteOff_.size();
        const std::size_t ccCount = cc_.size();
        for (const IRAudio::MidiInputEvent &event : events) {
            const IRAudio::MidiStatus status = event.message_.getStatusBits();
            if (status == IRAudio::kMidiStatus_NOTE_ON) {
                fire(noteOn_, noteOnCount, event);
            } else if (status == IRAudio::kMidiStatus_NOTE_OFF) {
                fire(noteOff_, noteOffCount, event);
            } else if (status == IRAudio::kMidiStatus_CONTROL_CHANGE) {
                fire(cc_, ccCount, event);
            }
        }
        --dispatchDepth_;
        compactUnlessDispatching();
    }

  private:
    static constexpr int kRemovedId = 0;
    int dispatchDepth_ = 0;

    int
    add(std::vector<HandlerEntry> &handlers,
        IRAudio::MidiChannel channel,
        sol::protected_function fn) {
        const int id = nextId_++;
        handlers.push_back({id, IRAudio::normalizeMidiChannel(channel), std::move(fn)});
        return id;
    }

    template <typename F> void forEachVector(F &&fn) {
        fn(noteOn_);
        fn(noteOff_);
        fn(cc_);
    }

    void compactUnlessDispatching() {
        if (dispatchDepth_ > 0) {
            return;
        }
        forEachVector([](std::vector<HandlerEntry> &handlers) {
            std::erase_if(handlers, [](const HandlerEntry &handler) {
                return handler.id_ == kRemovedId;
            });
        });
    }

    void fire(
        std::vector<HandlerEntry> &handlers, std::size_t count, const IRAudio::MidiInputEvent &event
    ) {
        for (std::size_t i = 0; i < count; ++i) {
            if (handlers[i].id_ == kRemovedId ||
                handlers[i].channel_ != event.message_.getChannelBits()) {
                continue;
            }
            sol::protected_function fn = handlers[i].fn_;
            sol::protected_function_result result =
                fn(static_cast<lua_Integer>(event.message_.getStatusBits()),
                   static_cast<lua_Integer>(event.message_.getChannelBits()),
                   static_cast<lua_Integer>(event.message_.data1_),
                   static_cast<lua_Integer>(event.message_.data2_),
                   static_cast<lua_Integer>(event.portHandle_));
            if (!result.valid()) {
                sol::error error = result;
                IRE_LOG_ERROR("IRAudio MIDI handler error: {}", error.what());
            }
        }
    }
};

} // namespace IRComponents

#endif /* COMPONENT_MIDI_LUA_HANDLERS_H */
