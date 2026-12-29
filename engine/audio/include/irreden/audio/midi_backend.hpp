#ifndef MIDI_BACKEND_H
#define MIDI_BACKEND_H

#include <irreden/ir_profile.hpp>
#include <irreden/audio/audio_control.hpp>
#include <irreden/audio/ir_audio_types.hpp>

#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

namespace IRAudio::detail {

using MidiCallback = void (*)(double, std::vector<unsigned char> *, void *);

class IMidiOutBackend {
  public:
    virtual ~IMidiOutBackend() = default;
    virtual unsigned int portCount() = 0;
    virtual std::string portName(unsigned int index) = 0;
    virtual void openPort(unsigned int index) = 0;
    virtual void sendMessage(const std::vector<unsigned char> &message) = 0;
};

class IMidiInBackend {
  public:
    virtual ~IMidiInBackend() = default;
    virtual unsigned int portCount() = 0;
    virtual std::string portName(unsigned int index) = 0;
    virtual void openPort(unsigned int index) = 0;
    virtual void setCallback(MidiCallback callback, void *userData) = 0;
};

using MidiOutBackendFactory = std::function<std::unique_ptr<IMidiOutBackend>()>;
using MidiInBackendFactory = std::function<std::unique_ptr<IMidiInBackend>()>;

MidiOutBackendFactory rtMidiOutBackendFactory();
MidiInBackendFactory rtMidiInBackendFactory();

template <typename Factory>
void enumerateMidiPorts(const Factory &factory, std::vector<std::string> &names) {
    names.clear();
    auto probe = factory();
    const unsigned int count = probe->portCount();
    names.reserve(count);
    for (unsigned int i = 0; i < count; ++i) {
        names.push_back(probe->portName(i));
    }
}

template <typename Ports> int allocateMidiLogicalHandle(int backendIndex, const Ports &ports) {
    const auto owned = [&ports](int handle) {
        for (const auto &port : ports) {
            if (port->logicalHandle_ == handle) {
                return true;
            }
        }
        return false;
    };
    if (!owned(backendIndex)) {
        return backendIndex;
    }
    int handle = 0;
    while (owned(handle)) {
        ++handle;
    }
    return handle;
}

struct MidiControl {
    std::chrono::milliseconds startup_ = kMidiStartupDeadline;
    std::chrono::milliseconds teardown_ = kAudioInputBackendDeadline;
    AudioControl thread_;
};

std::shared_ptr<MidiControl> rtMidiControl();

using MidiDeadline = AudioControl::Clock::time_point;

template <typename Factory>
void refreshMidiPortNames(
    MidiControl &control,
    MidiDeadline deadline,
    const Factory &factory,
    std::vector<std::string> &names,
    const char *direction
) {
    names.clear();
    struct Listing {
        std::vector<std::string> names_;
        std::string error_;
    };
    auto listing = std::make_shared<Listing>();
    const auto completion = control.thread_.run(deadline, [factory, listing](const auto &) {
        try {
            enumerateMidiPorts(factory, listing->names_);
        } catch (const std::exception &error) {
            listing->names_.clear();
            listing->error_ = error.what();
        }
    });
    if (completion != AudioControl::Completion::DONE) {
        IRE_LOG_WARN(
            "MIDI {}: client unavailable ({} ms limit); disabled",
            direction,
            control.startup_.count()
        );
    } else if (!listing->error_.empty()) {
        IRE_LOG_WARN("MIDI {}: client init failed ({}); disabled", direction, listing->error_);
    } else {
        names = std::move(listing->names_);
    }
}

// A fresh slot keeps late callbacks isolated from a subsequent restore.
template <typename Port> std::shared_ptr<Port> midiSlot(const Port &port) {
    auto slot = std::make_shared<Port>();
    slot->name_ = port.name_;
    slot->logicalHandle_ = port.logicalHandle_;
    slot->occurrence_ = port.occurrence_;
    slot->backendIndex_ = -1;
    return slot;
}

template <typename Port>
void releaseMidiPorts(
    MidiControl &control, MidiDeadline deadline, std::vector<std::shared_ptr<Port>> &ports
) {
    std::vector<std::shared_ptr<Port>> closing;
    for (auto &port : ports) {
        if (port->backend_) {
            closing.push_back(std::exchange(port, midiSlot(*port)));
        }
    }
    if (!closing.empty()) {
        control.thread_.close(deadline, [closing = std::move(closing)] {
            for (const auto &port : closing) {
                port->backend_.reset();
            }
        });
    }
}

template <typename Factory, typename Port, typename Attach>
bool openMidiBackend(
    MidiControl &control,
    MidiDeadline deadline,
    const Factory &factory,
    std::shared_ptr<Port> &port,
    int backendIndex,
    Attach attach,
    const char *direction
) {
    if (AudioControl::Clock::now() >= deadline) {
        return false;
    }
    auto candidate = midiSlot(*port);
    auto error = std::make_shared<std::string>();
    const auto completion = control.thread_.run(
        deadline,
        [factory, candidate, backendIndex, attach, error](const auto &) {
            try {
                auto backend = factory();
                backend->openPort(static_cast<unsigned int>(backendIndex));
                attach(*backend, *candidate);
                candidate->backendIndex_ = backendIndex;
                candidate->backend_ = std::move(backend);
            } catch (const std::exception &exception) {
                *error = exception.what();
            }
        },
        [candidate] { candidate->backend_.reset(); }
    );
    if (completion != AudioControl::Completion::DONE) {
        IRE_LOG_WARN(
            "MIDI {} port {} unavailable ({} ms limit)",
            direction,
            backendIndex,
            control.startup_.count()
        );
        return false;
    }
    if (!candidate->backend_) {
        IRE_LOG_WARN(
            "Failed to open MIDI {} port {} ({}): {}",
            direction,
            backendIndex,
            port->name_,
            *error
        );
        return false;
    }
    port = std::move(candidate);
    return true;
}

// Opens the first port whose name contains `portNameSubstring`, reopening a
// released slot for the same (name, occurrence) under its original handle. An
// exact-name request for an already-open port moves on to a later same-named
// endpoint, so equal-name devices open as distinct slots. Returns the logical
// handle, or -1.
template <typename Factory, typename Port, typename Attach>
int openMidiPort(
    MidiControl &control,
    MidiDeadline deadline,
    const Factory &factory,
    std::vector<std::string> &names,
    std::vector<std::shared_ptr<Port>> &ports,
    const std::string &portNameSubstring,
    const Attach &attach,
    const char *direction
) {
    refreshMidiPortNames(control, deadline, factory, names, direction);
    for (int i = 0; i < static_cast<int>(names.size()); ++i) {
        const std::string &name = names[i];
        if (name.find(portNameSubstring) == std::string::npos) {
            continue;
        }
        unsigned int occurrence = 0;
        for (int before = 0; before < i; ++before) {
            occurrence += names[before] == name ? 1U : 0U;
        }
        bool tryLaterDuplicate = false;
        for (auto &port : ports) {
            if (port->name_ != name || port->occurrence_ != occurrence) {
                continue;
            }
            if (port->backend_) {
                bool hasLaterDuplicate = false;
                for (int later = i + 1; later < static_cast<int>(names.size()); ++later) {
                    hasLaterDuplicate = hasLaterDuplicate || names[later] == name;
                }
                if (portNameSubstring == name && hasLaterDuplicate) {
                    tryLaterDuplicate = true;
                    break;
                }
                return port->logicalHandle_;
            }
            if (!openMidiBackend(control, deadline, factory, port, i, attach, direction)) {
                return -1;
            }
            IRE_LOG_INFO("Reopened MIDI {} port {}: {}", direction, port->logicalHandle_, name);
            return port->logicalHandle_;
        }
        if (tryLaterDuplicate) {
            continue;
        }
        auto port = std::make_shared<Port>();
        port->name_ = name;
        if (!openMidiBackend(control, deadline, factory, port, i, attach, direction)) {
            return -1;
        }
        port->logicalHandle_ = allocateMidiLogicalHandle(i, ports);
        port->occurrence_ = occurrence;
        const int handle = port->logicalHandle_;
        ports.push_back(std::move(port));
        IRE_LOG_INFO("Opened MIDI {} port {}: {}", direction, handle, name);
        return handle;
    }
    IRE_LOG_WARN(
        "No MIDI {} port matching '{}' — {} port(s) available",
        direction,
        portNameSubstring,
        names.size()
    );
    return -1;
}

// Reopens every released slot onto the endpoint with its exact name and
// same-name occurrence, never two slots onto one endpoint. Returns the names of
// the slots that stay closed.
template <typename Factory, typename Port, typename Attach>
std::vector<std::string> restoreMidiPorts(
    MidiControl &control,
    MidiDeadline deadline,
    const Factory &factory,
    std::vector<std::string> &names,
    std::vector<std::shared_ptr<Port>> &ports,
    const Attach &attach,
    const char *direction
) {
    refreshMidiPortNames(control, deadline, factory, names, direction);
    std::vector<std::string> lost;
    std::unordered_set<int> consumed;
    for (auto &port : ports) {
        if (port->backend_) {
            consumed.insert(port->backendIndex_);
            continue;
        }
        unsigned int occurrence = 0;
        int match = -1;
        for (int i = 0; i < static_cast<int>(names.size()); ++i) {
            if (names[i] != port->name_) {
                continue;
            }
            if (occurrence++ == port->occurrence_ && !consumed.contains(i)) {
                match = i;
                break;
            }
        }
        if (match >= 0 &&
            openMidiBackend(control, deadline, factory, port, match, attach, direction)) {
            consumed.insert(match);
            IRE_LOG_INFO(
                "Reopened MIDI {} port {}: {}",
                direction,
                port->logicalHandle_,
                port->name_
            );
            continue;
        }
        lost.push_back(port->name_);
        IRE_LOG_WARN(
            "Could not reopen MIDI {} port {} ({}): {}",
            direction,
            port->logicalHandle_,
            port->name_,
            match < 0 ? "endpoint is absent" : "open failed"
        );
    }
    return lost;
}

template <typename Port>
std::vector<int> openMidiHandles(const std::vector<std::shared_ptr<Port>> &ports) {
    std::vector<int> handles;
    for (const auto &port : ports) {
        if (port->backend_) {
            handles.push_back(port->logicalHandle_);
        }
    }
    return handles;
}

} // namespace IRAudio::detail

#endif /* MIDI_BACKEND_H */
