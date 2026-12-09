#ifndef MIDI_BACKEND_H
#define MIDI_BACKEND_H

#include <irreden/ir_profile.hpp>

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

// The port-table algorithm both MidiIn and MidiOut run over their own name list
// and port slots. `direction` ("In" / "Out") labels every log line. `attach`
// runs as `attach(backend, port)` after the backend opens and before the port
// takes ownership of it: input points the driver callback at the port's ring,
// output does nothing. The caller owns any locking.

// A client-init failure leaves `names` empty: the no-MIDI state, never a throw.
template <typename Factory>
void refreshMidiPortNames(
    const Factory &factory, std::vector<std::string> &names, const char *direction
) {
    try {
        enumerateMidiPorts(factory, names);
    } catch (const std::exception &error) {
        names.clear();
        IRE_LOG_WARN("MIDI {}: client init failed ({}); disabled", direction, error.what());
    }
}

// Leaves `port` untouched on failure.
template <typename Factory, typename Port, typename Attach>
bool openMidiBackend(
    const Factory &factory,
    Port &port,
    int backendIndex,
    const Attach &attach,
    const char *direction
) {
    try {
        auto backend = factory();
        backend->openPort(static_cast<unsigned int>(backendIndex));
        attach(*backend, port);
        port.backendIndex_ = backendIndex;
        port.backend_ = std::move(backend);
        return true;
    } catch (const std::exception &error) {
        IRE_LOG_WARN(
            "Failed to open MIDI {} port {} ({}): {}",
            direction,
            backendIndex,
            port.name_,
            error.what()
        );
        return false;
    }
}

// Opens the first port whose name contains `portNameSubstring`, reopening a
// released slot for the same (name, occurrence) under its original handle. An
// exact-name request for an already-open port moves on to a later same-named
// endpoint, so equal-name devices open as distinct slots. Returns the logical
// handle, or -1.
template <typename Factory, typename Port, typename Attach>
int openMidiPort(
    const Factory &factory,
    std::vector<std::string> &names,
    std::vector<std::unique_ptr<Port>> &ports,
    const std::string &portNameSubstring,
    const Attach &attach,
    const char *direction
) {
    refreshMidiPortNames(factory, names, direction);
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
            if (!openMidiBackend(factory, *port, i, attach, direction)) {
                return -1;
            }
            IRE_LOG_INFO("Reopened MIDI {} port {}: {}", direction, port->logicalHandle_, name);
            return port->logicalHandle_;
        }
        if (tryLaterDuplicate) {
            continue;
        }
        // The port exists before its backend opens: an input ring's address
        // must be stable before the driver thread is handed it.
        auto port = std::make_unique<Port>();
        port->name_ = name;
        if (!openMidiBackend(factory, *port, i, attach, direction)) {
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
    const Factory &factory,
    std::vector<std::string> &names,
    std::vector<std::unique_ptr<Port>> &ports,
    const Attach &attach,
    const char *direction
) {
    refreshMidiPortNames(factory, names, direction);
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
        if (match >= 0 && openMidiBackend(factory, *port, match, attach, direction)) {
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
std::vector<int> openMidiHandles(const std::vector<std::unique_ptr<Port>> &ports) {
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
