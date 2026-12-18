#ifndef COMPONENT_MODIFIER_FIELDS_H
#define COMPONENT_MODIFIER_FIELDS_H

// The world's modifier field registry: field names, value types and the
// framework's decay flag, held by one singleton entity per world. The
// accessors live in `modifier_field_registry.hpp`.
//
// See docs/design/modifiers.md §Public API surface.

#include <irreden/common/components/component_modifiers.hpp>

#include <atomic>
#include <cstddef>
#include <deque>
#include <string>
#include <utility>
#include <vector>

namespace IRPrefab::Modifier::detail {

// FieldBindingId is a dense integer; index 0 is reserved for
// kInvalidFieldId so default-constructed Modifier{} cannot resolve.
// Registration is single-threaded (init phase). Lookups are O(1).
class FieldRegistry {
  public:
    FieldRegistry() {
        m_types.reserve(64);
        m_names.emplace_back(); // index 0 reserved (kInvalidFieldId)
        m_types.push_back(IRComponents::FieldValueType::SCALAR);
    }

    // The ECS copies a component into its column and moves it with its row.
    // Both happen on the main thread only, so a relaxed copy of the flag is
    // enough.
    FieldRegistry(const FieldRegistry &other)
        : m_names(other.m_names)
        , m_types(other.m_types)
        , m_decayArmed(other.decayArmed()) {}

    FieldRegistry(FieldRegistry &&other) noexcept
        : m_names(std::move(other.m_names))
        , m_types(std::move(other.m_types))
        , m_decayArmed(other.decayArmed()) {}

    FieldRegistry &operator=(const FieldRegistry &other) {
        m_names = other.m_names;
        m_types = other.m_types;
        m_decayArmed.store(other.decayArmed(), std::memory_order_relaxed);
        return *this;
    }

    FieldRegistry &operator=(FieldRegistry &&other) noexcept {
        m_names = std::move(other.m_names);
        m_types = std::move(other.m_types);
        m_decayArmed.store(other.decayArmed(), std::memory_order_relaxed);
        return *this;
    }

    IRComponents::FieldBindingId registerField(
        const char *name, IRComponents::FieldValueType type = IRComponents::FieldValueType::SCALAR
    ) {
        if (name == nullptr)
            return IRComponents::kInvalidFieldId;
        const auto existing = findFieldId(name);
        if (existing != IRComponents::kInvalidFieldId)
            return existing;
        const auto id = static_cast<IRComponents::FieldBindingId>(m_names.size());
        m_names.emplace_back(name);
        m_types.push_back(type);
        return id;
    }

    IRComponents::FieldBindingId registerFieldVec3(const char *name) {
        return registerField(name, IRComponents::FieldValueType::VEC3);
    }

    IRComponents::FieldBindingId registerFieldQuat(const char *name) {
        return registerField(name, IRComponents::FieldValueType::QUAT);
    }

    const char *fieldName(IRComponents::FieldBindingId id) const {
        if (id == IRComponents::kInvalidFieldId || id >= m_names.size())
            return nullptr;
        return m_names[id].c_str();
    }

    // Returns SCALAR for unregistered ids. Push paths consult this to
    // route to the correct internal vector (scalar vs vec3); a wrong-type
    // push is a silent no-op rather than a defensive crash since the
    // caller bug is local.
    IRComponents::FieldValueType fieldType(IRComponents::FieldBindingId id) const {
        if (id == IRComponents::kInvalidFieldId || id >= m_types.size())
            return IRComponents::FieldValueType::SCALAR;
        return m_types[id];
    }

    // Linear scan over registered names. v1 field counts are small
    // (~tens) so a hash-by-name is unjustified; if a creation registers
    // hundreds of fields, swap this for an unordered_map<string_view,
    // FieldBindingId>. The Lua bindings call this per `IRModifier.add`
    // when the caller passes a field name string instead of a numeric
    // binding id; the registry owns a copy of every name, so equal names
    // from distinct buffers must compare by content, not pointer.
    IRComponents::FieldBindingId findFieldId(const char *name) const {
        if (name == nullptr)
            return IRComponents::kInvalidFieldId;
        for (std::size_t i = 1; i < m_names.size(); ++i) {
            if (m_names[i] == name) {
                return static_cast<IRComponents::FieldBindingId>(i);
            }
        }
        return IRComponents::kInvalidFieldId;
    }

    std::size_t fieldCount() const {
        return m_names.size() - 1;
    }

    // Set while some `C_Modifiers` may hold a modifier whose lifetime is not
    // -1; `MODIFIER_DECAY` skips its rows while it is clear. Every push that
    // gives a per-entity modifier a finite lifetime arms it, from any thread:
    // the load before the store keeps an already-armed flag a shared read.
    // Only a completed decay pass that left no finite lifetime clears it, so
    // a stale set costs one scan and a missed arm loses expiries. Relaxed
    // order suffices: the scheduler's system boundaries order a push before
    // the next decay pass reads the flag.
    void armDecay() {
        if (!m_decayArmed.load(std::memory_order_relaxed)) {
            m_decayArmed.store(true, std::memory_order_relaxed);
        }
    }

    bool decayArmed() const {
        return m_decayArmed.load(std::memory_order_relaxed);
    }

    void clearDecay() {
        m_decayArmed.store(false, std::memory_order_relaxed);
    }

  private:
    // A deque never relocates elements on push_back, so the pointer
    // `fieldName` returns stays valid until the registry itself moves.
    std::deque<std::string> m_names;
    std::vector<IRComponents::FieldValueType> m_types;
    std::atomic<bool> m_decayArmed{true};
};

} // namespace IRPrefab::Modifier::detail

namespace IRComponents {

// The two fields SYSTEM_PROPAGATE_TRANSFORM reads. Every world registers
// them first, so their ids are the same constants in every world and in a
// world that has no `C_ModifierFields` yet.
inline constexpr FieldBindingId kTransformTranslationField = 1;
inline constexpr FieldBindingId kTransformScaleField = 2;
inline constexpr const char *kTransformTranslationFieldName = "TRANSFORM_TRANSLATION";
inline constexpr const char *kTransformScaleFieldName = "TRANSFORM_SCALE";

struct C_ModifierFields {
    IRPrefab::Modifier::detail::FieldRegistry registry_;

    // Registered first and in id order, so they take kTransformTranslationField
    // and kTransformScaleField.
    C_ModifierFields() {
        registry_.registerFieldVec3(kTransformTranslationFieldName);
        registry_.registerFieldVec3(kTransformScaleFieldName);
    }
};

} // namespace IRComponents

#endif /* COMPONENT_MODIFIER_FIELDS_H */
