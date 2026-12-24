#ifndef CADENCE_CLASS_TAGS_H
#define CADENCE_CLASS_TAGS_H

#include <irreden/ir_entity.hpp>
#include <irreden/system/components/component_cadence_class.hpp>
#include <irreden/system/ir_system_types.hpp>

#include <array>

namespace IRSystem {

/// The component ids of the cadence class tags, resolved once and then probed
/// per archetype node. The id of a tag no entity ever carried is
/// `kNullComponent`. Resolve again after a structural flush, which can
/// register a tag.
struct CadenceClassTags {
    std::array<IREntity::ComponentId, kCadenceClassCount> ids_{};

    static CadenceClassTags find() {
        IREntity::EntityManager &entities = IREntity::getEntityManager();
        static_assert(kCadenceClassCount == 4, "probe one tag per class");
        return CadenceClassTags{
            {entities.findComponentType<IRComponents::C_CadenceClass<0>>(),
             entities.findComponentType<IRComponents::C_CadenceClass<1>>(),
             entities.findComponentType<IRComponents::C_CadenceClass<2>>(),
             entities.findComponentType<IRComponents::C_CadenceClass<3>>()}
        };
    }

    bool carries(const IREntity::Archetype &type, CadenceClassId cls) const {
        return ids_[cls] != IREntity::kNullComponent && type.contains(ids_[cls]);
    }

    /// The class of every row of an archetype: its tag's, or class 0.
    CadenceClassId classOf(const IREntity::Archetype &type) const {
        for (CadenceClassId cls = 1; cls < kCadenceClassCount; ++cls) {
            if (carries(type, cls)) {
                return cls;
            }
        }
        return kDefaultCadenceClass;
    }
};

} // namespace IRSystem

#endif /* CADENCE_CLASS_TAGS_H */
