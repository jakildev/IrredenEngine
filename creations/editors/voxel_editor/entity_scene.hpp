#ifndef IR_VOXEL_EDITOR_ENTITY_SCENE_H
#define IR_VOXEL_EDITOR_ENTITY_SCENE_H

#include <irreden/asset/voxel_set_format.hpp>
#include <irreden/common/components/component_local_transform.hpp>
#include <irreden/common/components/component_rotation_mode.hpp>
#include <irreden/common/components/entity_anchor.hpp>
#include <irreden/common/rotation_mode.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/render/components/component_gizmo_handle.hpp>
#include <irreden/render/components/component_lod_tier_override.hpp>
#include <irreden/render/gizmo.hpp>
#include <irreden/script/ir_script_utils.hpp>
#include <irreden/script/prefab_api.hpp>
#include <irreden/utility/path_utils.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/voxel/dense_bridge.hpp>
#include <irreden/voxel/grid_rotation.hpp>
#include <irreden/math/sdf.hpp>

#include "array_placement.hpp"
#include "component_records.hpp"
#include "composite_save_transaction.hpp"
#include "module_session_view.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace IRVoxelEditor {

enum class EditorPartKind { VOXEL_SET, SHAPE };

struct EditorPart {
    IREntity::EntityId entity_ = IREntity::kNullEntity;
    std::string id_;
    EditorPartKind kind_ = EditorPartKind::VOXEL_SET;
    IRComponents::RotationMode mode_ = IRComponents::RotationMode::GRID;
    IRMath::ivec2 canvasSize_{0};
    IRRender::LodLevel lodMin_ = IRRender::LodLevel::LOD_4;
    IRRender::LodLevel lodMax_ = IRRender::LodLevel::LOD_0;
    bool resident_ = false;
    std::vector<ComponentRecord> components_;
    int groupId_ = 0;
    IRMath::vec3 groupAxis_ = IRMath::vec3(0.0f, 0.0f, 1.0f);
    int rotationalOrder_ = 0;
    // The module recipe APPLY last wrote into this part, which its handles
    // drag and its class mask keeps.
    std::optional<PartRecipeBinding> recipeBinding_;
    std::string parentId_;
};

// The root as a component-attach target; a part is its index.
constexpr int kEntitySceneRootTarget = -1;

struct EntitySceneResult {
    bool ok_ = false;
    std::string error_;
};

struct EntitySceneCloneResult {
    std::vector<IREntity::EntityId> entities_;
    std::string error_;
};

using EntityScenePartPayload =
    std::variant<IRAsset::DenseVoxelSet, IRComponents::C_ShapeDescriptor>;

struct DetachedEditorChild {
    std::string id_;
    IRComponents::C_LocalTransform transform_;
};

struct RemovedEditorPart {
    EditorPart part_;
    std::size_t index_ = 0;
    IRComponents::C_LocalTransform transform_;
    EntityScenePartPayload payload_;
    std::vector<DetachedEditorChild> detachedChildren_;
    IRComponents::EntityAnchor voxelAnchor_ = IRComponents::EntityAnchor::CORNER;

    std::size_t byteSize() const {
        std::size_t bytes = sizeof(RemovedEditorPart) + part_.id_.size() + part_.parentId_.size();
        for (const DetachedEditorChild &child : detachedChildren_) {
            bytes += sizeof(DetachedEditorChild) + child.id_.size();
        }
        for (const ComponentRecord &component : part_.components_) {
            bytes += sizeof(ComponentRecord) + component.name_.size() + component.overrides_.size();
            for (const ComponentField &field : component.fields_) {
                bytes += sizeof(ComponentField) + field.name_.size();
                if (const auto *text = std::get_if<std::string>(&field.value_)) {
                    bytes += text->size();
                }
            }
        }
        if (const auto *dense = std::get_if<IRAsset::DenseVoxelSet>(&payload_)) {
            bytes += dense->voxels_.size() * sizeof(IRAsset::VoxelRecord);
            bytes += dense->layers_.size() * sizeof(IRAsset::LayerInfo);
            bytes += dense->frames_.size() * sizeof(IRAsset::FramePose);
            bytes += dense->meta_.size() * sizeof(IRAsset::MetaEntry);
            for (const IRAsset::LayerInfo &layer : dense->layers_) {
                bytes += layer.name_.size() + layer.bitmask_.size() * sizeof(std::uint64_t);
            }
            for (const IRAsset::FramePose &frame : dense->frames_) {
                bytes += frame.offsets_.size() * sizeof(IRMath::vec3);
            }
            for (const IRAsset::MetaEntry &entry : dense->meta_) {
                bytes += entry.key_.size() + entry.value_.size();
            }
        }
        return bytes;
    }
};

// Local position, relative to the translation, of cell (0,0,0) of a set of
// @p size whose integer bounds start at @p boundsMin. CORNER keeps the authored
// bounds; any other anchor fixes the origin from the extent, which integer
// bounds cannot carry.
inline IRMath::vec3 anchoredLocalOrigin(
    IRComponents::EntityAnchor anchor, IRMath::ivec3 boundsMin, IRMath::ivec3 size
) {
    return anchor == IRComponents::EntityAnchor::CORNER ? IRMath::vec3(boundsMin)
                                                        : IRComponents::anchorOffset(anchor, size);
}

inline IRMath::vec3 voxelSetLocalOrigin(const IRComponents::C_VoxelSetNew &set) {
    return anchoredLocalOrigin(set.anchor_, set.localOriginMin(), set.size_);
}

// True when a box of @p size cells whose cell (0,0,0) sits at @p origin is
// centred on the local origin: the quantity REBUILD_DETACHED_VOXELS asserts of
// a re-voxelize pool, so a part may enter DETACHED_REVOXELIZE only when this
// holds for its set. An empty box is centred.
inline bool boxIsCenteredOnOrigin(IRMath::vec3 origin, IRMath::ivec3 size) {
    if (size.x <= 0 || size.y <= 0 || size.z <= 0) {
        return true;
    }
    return IRPrefab::GridRotation::poolIsOriginCentered(2, [&](int corner) {
        return corner == 0 ? origin : origin + IRMath::vec3(size - IRMath::ivec3(1));
    });
}

inline bool voxelSetIsCentered(const IRComponents::C_VoxelSetNew &set) {
    return boxIsCenteredOnOrigin(voxelSetLocalOrigin(set), set.size_);
}

struct EntitySceneRestoreResult {
    IREntity::EntityId entity_ = IREntity::kNullEntity;
    std::string error_;

    bool ok() const {
        return entity_ != IREntity::kNullEntity;
    }
};

class EntityScene {
  public:
    bool active() const {
        return m_root != IREntity::kNullEntity;
    }

    IREntity::EntityId root() const {
        return m_root;
    }

    const std::vector<EditorPart> &parts() const {
        return m_parts;
    }

    std::vector<EditorPart> &parts() {
        return m_parts;
    }

    EditorPart *selectedPart() {
        return m_selected >= 0 && m_selected < static_cast<int>(m_parts.size())
                   ? &m_parts[static_cast<std::size_t>(m_selected)]
                   : nullptr;
    }

    EditorPart *findPart(const std::string &id) {
        const auto found = std::find_if(m_parts.begin(), m_parts.end(), [&id](const auto &part) {
            return part.id_ == id;
        });
        return found == m_parts.end() ? nullptr : &*found;
    }

    const EditorPart *findPart(const std::string &id) const {
        const auto found = std::find_if(m_parts.begin(), m_parts.end(), [&id](const auto &part) {
            return part.id_ == id;
        });
        return found == m_parts.end() ? nullptr : &*found;
    }

    EntitySceneResult
    reparentPart(const std::string &id, const std::string &parentId, bool preserveWorld = true) {
        EditorPart *part = findPart(id);
        const EditorPart *parent = parentId.empty() ? nullptr : findPart(parentId);
        if (!part || (!parentId.empty() && !parent)) {
            return {false, "part or parent does not exist"};
        }
        for (const EditorPart *ancestor = parent; ancestor;
             ancestor = ancestor->parentId_.empty() ? nullptr : findPart(ancestor->parentId_)) {
            if (ancestor->id_ == id)
                return {false, "a part cannot be parented to itself or its descendant"};
        }
        IRComponents::C_LocalTransform local =
            IREntity::getComponent<IRComponents::C_LocalTransform>(part->entity_);
        if (preserveWorld) {
            const IRMath::SQT world = authoredTransform(id);
            const IRMath::SQT parentWorld = authoredTransform(parentId);
            if (parentWorld.scale_.x == 0.0f || parentWorld.scale_.y == 0.0f ||
                parentWorld.scale_.z == 0.0f) {
                return {false, "cannot preserve position under a zero-scale parent"};
            }
            const IRMath::vec4 inverseRotation = IRMath::quatInverse(parentWorld.rotation_);
            local.translation_ = IRMath::rotateVectorByQuat(
                                     world.translation_ - parentWorld.translation_,
                                     inverseRotation
                                 ) /
                                 parentWorld.scale_;
            local.rotation_ = IRMath::quatMul(inverseRotation, world.rotation_);
            local.scale_ = world.scale_ / parentWorld.scale_;
        }
        const IREntity::EntityId parentEntity = parent ? parent->entity_ : m_root;
        IREntity::setParent(part->entity_, parentEntity);
        IREntity::setComponent(part->entity_, local);
        part->parentId_ = parentId;
        return {true, {}};
    }

    const EditorPart *selectedPart() const {
        return m_selected >= 0 && m_selected < static_cast<int>(m_parts.size())
                   ? &m_parts[static_cast<std::size_t>(m_selected)]
                   : nullptr;
    }

    int selectedIndex() const {
        return m_selected;
    }

    IREntity::EntityId targetEntity(int target) const {
        if (target == kEntitySceneRootTarget)
            return m_root;
        return target >= 0 && target < static_cast<int>(m_parts.size())
                   ? m_parts[static_cast<std::size_t>(target)].entity_
                   : IREntity::kNullEntity;
    }

    // Nullptr for a target that does not exist.
    std::vector<ComponentRecord> *targetComponents(int target) {
        if (target == kEntitySceneRootTarget)
            return active() ? &m_rootComponents : nullptr;
        return target >= 0 && target < static_cast<int>(m_parts.size())
                   ? &m_parts[static_cast<std::size_t>(target)].components_
                   : nullptr;
    }

    IREntity::EntityId selectedEntity() const {
        return m_selected >= 0 && m_selected < static_cast<int>(m_parts.size())
                   ? m_parts[static_cast<std::size_t>(m_selected)].entity_
                   : IREntity::kNullEntity;
    }

    IREntity::EntityId previewEntity() const {
        return m_previewEntity;
    }

    void setPreviewEntity(IREntity::EntityId entity) {
        m_previewEntity = entity;
        m_previewSourceEntity = selectedEntity();
        stageTierOverride(entity);
        if (const EditorPart *part = selectedPart()) {
            applyBand(entity, part->kind_, part->lodMin_, part->lodMax_);
        }
    }

    IREntity::EntityId previewSourceEntity() const {
        return m_previewSourceEntity;
    }

    void setPartRenderState(
        IREntity::EntityId entity, IRComponents::RotationMode mode, IRMath::ivec2 canvasSize
    ) {
        for (EditorPart &part : m_parts) {
            if (part.entity_ == entity) {
                part.mode_ = mode;
                part.canvasSize_ = canvasSize;
                return;
            }
        }
    }

    void destroyPreview() {
        if (m_previewEntity != IREntity::kNullEntity && IREntity::entityExists(m_previewEntity)) {
            IREntity::destroyEntity(m_previewEntity);
        }
        m_previewEntity = IREntity::kNullEntity;
        m_previewSourceEntity = IREntity::kNullEntity;
    }

    void begin() {
        clear();
        m_root = createRoot();
    }

    // Takes ownership of a standalone authored set without rebuilding its payload.
    // An existing parent is refused: callers must explicitly detach it first.
    IREntity::EntityId adoptVoxelPart(IREntity::EntityId entity) {
        auto &manager = IREntity::getEntityManager();
        if (!IREntity::entityExists(entity) || manager.getParent(entity) != IREntity::kNullEntity ||
            !manager.getComponentOptional<IRComponents::C_VoxelSetNew>(entity) ||
            !manager.getComponentOptional<IRComponents::C_LocalTransform>(entity)) {
            return IREntity::kNullEntity;
        }
        if (!active())
            begin();
        const auto *set = *manager.getComponentOptional<IRComponents::C_VoxelSetNew>(entity);
        const auto fine = set->lodMax_;
        const auto coarse = set->lodMin_;
        const auto mode = manager.getComponentOptional<IRComponents::C_RotationMode>(entity);
        const auto authoredMode = mode ? (*mode)->mode_ : IRComponents::RotationMode::GRID;
        if (!mode)
            IREntity::setComponent(entity, IRComponents::C_RotationMode{authoredMode});
        appendPart(entity, "part_" + std::to_string(m_nextPartId++), EditorPartKind::VOXEL_SET);
        m_parts.back().mode_ = authoredMode;
        if (const auto canvas = manager.getComponentOptional<IRComponents::C_EntityCanvas>(entity))
            m_parts.back().canvasSize_ = (*canvas)->canvasSize_;
        m_parts.back().lodMax_ = fine;
        m_parts.back().lodMin_ = coarse;
        return entity;
    }

    IREntity::EntityId addVoxelPart(
        IRMath::ivec3 size,
        IRMath::vec3 translation,
        IRComponents::EntityAnchor anchor,
        IRMath::Color color = IRMath::Color{200, 200, 210, 255}
    ) {
        if (!active()) {
            begin();
        }
        const std::string id = "part_" + std::to_string(m_nextPartId++);
        const IREntity::EntityId entity = IREntity::createEntity(
            IRComponents::C_LocalTransform{translation},
            IRComponents::C_VoxelSetNew{size, color, anchor},
            IRComponents::C_RotationMode{IRComponents::RotationMode::GRID}
        );
        return appendPart(entity, id, EditorPartKind::VOXEL_SET);
    }

    IREntity::EntityId addShapePart(
        const IRPrefab::Prefab::PrefabShapeDescription &shape,
        const IRComponents::C_LocalTransform &transform
    ) {
        if (!active()) {
            begin();
        }
        const std::string id = "part_" + std::to_string(m_nextPartId++);
        IRComponents::C_ShapeDescriptor descriptor{shape.type_, shape.params_, shape.color_};
        descriptor.flags_ = shape.flags_;
        const IREntity::EntityId entity = IREntity::createEntity(
            transform,
            descriptor,
            IRComponents::C_RotationMode{IRComponents::RotationMode::GRID}
        );
        return appendPart(entity, id, EditorPartKind::SHAPE);
    }

    // Sets the part's inclusive band and mirrors it onto the part's own
    // C_VoxelSetNew / C_ShapeDescriptor, so the engine's LOD gate previews the
    // band. Requires fine <= coarse: the manifest reader rejects an inverted band.
    void setPartBand(int index, IRRender::LodLevel fine, IRRender::LodLevel coarse) {
        EditorPart &part = m_parts[static_cast<std::size_t>(index)];
        part.lodMax_ = fine;
        part.lodMin_ = coarse;
        applyBand(part);
        if (part.entity_ == m_previewSourceEntity && m_previewEntity != IREntity::kNullEntity) {
            applyBand(m_previewEntity, part.kind_, part.lodMin_, part.lodMax_);
        }
    }

    // Pins every scene entity to @p tier, or with nullopt removes the pin so
    // they follow the camera-zoom tier again. Callable from a system tick: the
    // pins are staged and land at the next structural flush. Parts added or
    // loaded later take the same state.
    void setTierOverride(std::optional<IRRender::LodLevel> tier) {
        m_tierOverride = tier;
        if (!active()) {
            return;
        }
        stageTierOverride(m_root);
        for (const EditorPart &part : m_parts) {
            stageTierOverride(part.entity_);
        }
        if (m_previewEntity != IREntity::kNullEntity) {
            stageTierOverride(m_previewEntity);
        }
    }

    std::optional<IRRender::LodLevel> tierOverride() const {
        return m_tierOverride;
    }

    EntitySceneCloneResult cloneSelected(
        IRScript::LuaScript &script,
        const std::vector<IRComponents::C_LocalTransform> &offsets,
        IRMath::vec3 groupAxis,
        int rotationalOrder
    ) {
        EntitySceneCloneResult result;
        if (selectedEntity() == IREntity::kNullEntity || offsets.empty()) {
            return result;
        }

        const EditorPart source = m_parts[static_cast<std::size_t>(m_selected)];
        const auto sourceTransform =
            IREntity::getComponent<IRComponents::C_LocalTransform>(source.entity_);
        const int groupId = m_nextGroupId++;
        result.entities_.reserve(offsets.size());
        std::vector<EditorPart> clones;
        clones.reserve(offsets.size());
        for (const IRComponents::C_LocalTransform &offset : offsets) {
            const auto transform = arrayCopyTransform(sourceTransform, offset);
            const std::string id = "part_" + std::to_string(m_nextPartId++);
            IREntity::EntityId entity = IREntity::kNullEntity;
            if (source.kind_ == EditorPartKind::SHAPE) {
                const auto shape =
                    IREntity::getComponent<IRComponents::C_ShapeDescriptor>(source.entity_);
                entity = IREntity::createEntity(
                    transform,
                    shape,
                    IRComponents::C_RotationMode{source.mode_}
                );
            } else {
                const auto &set =
                    IREntity::getComponent<IRComponents::C_VoxelSetNew>(source.entity_);
                entity = IREntity::createEntity(
                    transform,
                    IRPrefab::DenseVoxel::toComponent(
                        IRPrefab::DenseVoxel::fromComponent(set),
                        set.anchor_
                    ),
                    IRComponents::C_RotationMode{source.mode_}
                );
            }
            IREntity::setParent(
                entity,
                source.parentId_.empty() ? m_root : findPart(source.parentId_)->entity_
            );
            EditorPart clone{
                entity,
                id,
                source.kind_,
                source.mode_,
                source.canvasSize_,
                source.lodMin_,
                source.lodMax_,
                source.resident_,
                source.components_,
                groupId,
                groupAxis,
                rotationalOrder,
                source.recipeBinding_,
                source.parentId_
            };
            applyBand(clone);
            applyTierOverride(entity);
            stageRotationModeReconcile(entity, source.mode_, source.canvasSize_);
            for (ComponentRecord &component : clone.components_) {
                if (const auto error = applyComponentRecord(script, entity, component)) {
                    IREntity::destroyEntity(entity);
                    for (IREntity::EntityId created : result.entities_) {
                        IREntity::destroyEntity(created);
                    }
                    result.entities_.clear();
                    result.error_ = *error;
                    return result;
                }
            }
            clones.push_back(std::move(clone));
            result.entities_.push_back(entity);
        }
        m_parts.insert(
            m_parts.end(),
            std::make_move_iterator(clones.begin()),
            std::make_move_iterator(clones.end())
        );
        select(static_cast<int>(m_parts.size()) - 1, false);
        return result;
    }

    void removeParts(const std::vector<IREntity::EntityId> &entities) {
        if (std::find(entities.begin(), entities.end(), m_previewSourceEntity) != entities.end()) {
            destroyPreview();
        }
        destroySelectionGizmos();
        for (EditorPart &part : m_parts) {
            if (part.parentId_.empty() ||
                std::find(entities.begin(), entities.end(), part.entity_) != entities.end())
                continue;
            const EditorPart *parent = findPart(part.parentId_);
            if (parent &&
                std::find(entities.begin(), entities.end(), parent->entity_) != entities.end()) {
                reparentPart(part.id_, {});
            }
        }
        for (IREntity::EntityId entity : entities) {
            if (IREntity::entityExists(entity)) {
                IREntity::destroyEntity(entity);
            }
        }
        m_parts.erase(
            std::remove_if(
                m_parts.begin(),
                m_parts.end(),
                [&](const EditorPart &part) {
                    return std::find(entities.begin(), entities.end(), part.entity_) !=
                           entities.end();
                }
            ),
            m_parts.end()
        );
        m_selected = m_parts.empty()
                         ? -1
                         : IRMath::clamp(m_selected, 0, static_cast<int>(m_parts.size()) - 1);
    }

    std::optional<RemovedEditorPart> removeSelectedPart() {
        if (!active() || selectedPart() == nullptr) {
            return std::nullopt;
        }

        const EditorPart &selected = *selectedPart();
        std::optional<RemovedEditorPart> removed = snapshotPart(selected.entity_);
        if (!removed) {
            return std::nullopt;
        }
        removeParts({selected.entity_});
        return removed;
    }

    std::optional<RemovedEditorPart> snapshotPart(IREntity::EntityId entity) const {
        const auto selectedIt =
            std::find_if(m_parts.begin(), m_parts.end(), [entity](const auto &part) {
                return part.entity_ == entity;
            });
        if (selectedIt == m_parts.end()) {
            return std::nullopt;
        }
        const EditorPart &selected = *selectedIt;
        RemovedEditorPart removed;
        removed.part_ = selected;
        removed.index_ = static_cast<std::size_t>(std::distance(m_parts.begin(), selectedIt));
        removed.transform_ =
            IREntity::getComponent<IRComponents::C_LocalTransform>(selected.entity_);
        for (const EditorPart &child : m_parts) {
            if (child.parentId_ == selected.id_) {
                removed.detachedChildren_.push_back(
                    {child.id_,
                     IREntity::getComponent<IRComponents::C_LocalTransform>(child.entity_)}
                );
            }
        }
        if (selected.kind_ == EditorPartKind::SHAPE) {
            removed.payload_ =
                IREntity::getComponent<IRComponents::C_ShapeDescriptor>(selected.entity_);
        } else {
            const auto &set = IREntity::getComponent<IRComponents::C_VoxelSetNew>(selected.entity_);
            removed.voxelAnchor_ = set.anchor_;
            removed.payload_ = IRPrefab::DenseVoxel::fromComponent(set);
        }
        return removed;
    }

    EntitySceneRestoreResult
    restorePart(IRScript::LuaScript &script, const RemovedEditorPart &removed) {
        if (!active()) {
            return {IREntity::kNullEntity, "entity scene is not active"};
        }

        const EditorPart *parent =
            removed.part_.parentId_.empty() ? nullptr : findPart(removed.part_.parentId_);
        if (!removed.part_.parentId_.empty() && !parent) {
            return {IREntity::kNullEntity, "the restored part's parent does not exist"};
        }
        const IREntity::EntityId parentEntity = parent ? parent->entity_ : m_root;
        IREntity::EntityId entity = IREntity::kNullEntity;
        if (removed.part_.kind_ == EditorPartKind::SHAPE) {
            entity = IREntity::createEntity(
                removed.transform_,
                std::get<IRComponents::C_ShapeDescriptor>(removed.payload_),
                IRComponents::C_RotationMode{removed.part_.mode_}
            );
        } else {
            entity = IREntity::createEntity(
                removed.transform_,
                IRPrefab::DenseVoxel::toComponent(
                    std::get<IRAsset::DenseVoxelSet>(removed.payload_),
                    removed.voxelAnchor_
                ),
                IRComponents::C_RotationMode{removed.part_.mode_}
            );
        }
        IREntity::setParent(entity, parentEntity);

        EditorPart restored = removed.part_;
        restored.entity_ = entity;
        applyBand(restored);
        applyTierOverride(entity);
        for (ComponentRecord &component : restored.components_) {
            if (const auto error = applyComponentRecord(script, entity, component)) {
                IREntity::destroyEntity(entity);
                return {IREntity::kNullEntity, *error};
            }
        }
        stageRotationModeReconcile(entity, restored.mode_, restored.canvasSize_);

        const std::size_t index = IRMath::min(removed.index_, m_parts.size());
        m_parts.insert(m_parts.begin() + static_cast<std::ptrdiff_t>(index), std::move(restored));
        for (const DetachedEditorChild &detached : removed.detachedChildren_) {
            if (EditorPart *child = findPart(detached.id_)) {
                IREntity::setParent(child->entity_, entity);
                IREntity::setComponent(child->entity_, detached.transform_);
                child->parentId_ = removed.part_.id_;
            }
        }
        select(static_cast<int>(index), false);
        return {entity, {}};
    }

    IREntity::EntityId select(int index, bool createGizmos = true) {
        destroySelectionGizmos();
        if (m_parts.empty()) {
            m_selected = -1;
            return IREntity::kNullEntity;
        }
        m_selected = IRMath::clamp(index, 0, static_cast<int>(m_parts.size()) - 1);
        const IREntity::EntityId selected = selectedEntity();
        if (createGizmos) {
            const float clearance = partViewClearance(*selectedPart());
            IRPrefab::Gizmo::createTranslateGizmoForAnchor(selected, clearance);
            IRPrefab::Gizmo::createRotateGizmoForAnchor(selected, clearance);
        }
        return selected;
    }

    // Radius, in world units, of a sphere centred on @p part's translation
    // that holds everything the part draws: the farthest corner of a voxel
    // set's local box, or an SDF's bounding radius, under the part's absolute
    // scale. The part's rotation does not change it. Read at selection, as the
    // clearance of the part's gizmo; no edit path changes a part's extent.
    float partViewClearance(const EditorPart &part) const {
        const IRMath::vec3 scale = IRMath::abs(
            IREntity::getComponent<IRComponents::C_LocalTransform>(m_root).scale_ *
            IREntity::getComponent<IRComponents::C_LocalTransform>(part.entity_).scale_
        );
        if (part.kind_ == EditorPartKind::SHAPE) {
            const auto &shape =
                IREntity::getComponent<IRComponents::C_ShapeDescriptor>(part.entity_);
            return IRMath::SDF::boundingRadius(shape.shapeType_, shape.params_) *
                   IRMath::max(scale.x, IRMath::max(scale.y, scale.z));
        }
        const auto &set = IREntity::getComponent<IRComponents::C_VoxelSetNew>(part.entity_);
        const IRMath::vec3 boxMin = voxelSetLocalOrigin(set) - IRMath::vec3(0.5f);
        const IRMath::vec3 boxMax = boxMin + IRMath::vec3(set.size_);
        return IRMath::length(IRMath::max(IRMath::abs(boxMin), IRMath::abs(boxMax)) * scale);
    }

    void clear() {
        if (m_root != IREntity::kNullEntity && IREntity::entityExists(m_root)) {
            IREntity::destroyTree(m_root);
        }
        m_root = IREntity::kNullEntity;
        m_rootComponents.clear();
        m_parts.clear();
        m_selected = -1;
        m_nextPartId = 0;
        m_nextGroupId = 1;
        m_previewEntity = IREntity::kNullEntity;
        m_previewSourceEntity = IREntity::kNullEntity;
    }

    EntitySceneResult save(
        const std::string &dir,
        const std::string &baseName,
        const std::vector<ModuleRecipe> &recipes = {}
    ) const {
        if (!active()) {
            return {false, "entity scene is not active"};
        }
        std::error_code directoryError;
        std::filesystem::create_directories(dir, directoryError);
        if (directoryError) {
            return {false, "could not create '" + dir + "': " + directoryError.message()};
        }
        CompositeSaveTransaction transaction;
        if (!transaction.begin(dir, baseName)) {
            return {false, transaction.error()};
        }

        std::vector<std::string> optionalSidecars;
        IRPrefab::Prefab::PrefabDescription description;
        description.version_ = std::any_of(
                                   m_parts.begin(),
                                   m_parts.end(),
                                   [](const auto &part) { return !part.parentId_.empty(); }
                               )
                                   ? 3
                                   : 2;
        description.components_ = describeComponents(m_rootComponents);
        description.parts_.reserve(m_parts.size());
        for (const EditorPart &editorPart : m_parts) {
            IRPrefab::Prefab::PrefabPartDescription part;
            part.id_ = editorPart.id_;
            part.parentId_ = editorPart.parentId_;
            part.transform_ =
                IREntity::getComponent<IRComponents::C_LocalTransform>(editorPart.entity_);
            part.rotationMode_ = editorPart.mode_;
            part.canvasSize_ = editorPart.canvasSize_;
            part.lodMin_ = editorPart.lodMin_;
            part.lodMax_ = editorPart.lodMax_;
            part.resident_ = editorPart.resident_;
            part.components_ = describeComponents(editorPart.components_);

            if (editorPart.kind_ == EditorPartKind::SHAPE) {
                const auto &shape =
                    IREntity::getComponent<IRComponents::C_ShapeDescriptor>(editorPart.entity_);
                part.shape_ = IRPrefab::Prefab::PrefabShapeDescription{
                    shape.shapeType_,
                    shape.params_,
                    shape.color_,
                    shape.flags_
                };
            } else {
                const auto &set =
                    IREntity::getComponent<IRComponents::C_VoxelSetNew>(editorPart.entity_);
                IRAsset::DenseVoxelSet dense = IRPrefab::DenseVoxel::fromComponent(set);
                const std::string filename = baseName + "_" + editorPart.id_ + ".vxs";
                const auto stagedPath = transaction.stageFile(filename);
                if (!stagedPath) {
                    return {false, transaction.error()};
                }
                const std::string voxelPath = IRUtility::joinPath(dir, filename, "");
                if (const IRAsset::BinaryStatus status =
                        IRAsset::saveDenseVoxelSet(stagedPath->string(), dense);
                    !status.ok()) {
                    return {
                        false,
                        "failed to save voxel part '" + editorPart.id_ + "': " + status.message_
                    };
                }
                std::error_code sidecarError;
                if (std::filesystem::is_regular_file(
                        stagedPath->string() + ".json",
                        sidecarError
                    )) {
                    optionalSidecars.push_back(filename + ".json");
                }
                part.voxelRef_ = voxelPath;
                part.anchor_ = set.anchor_;
            }
            description.parts_.push_back(std::move(part));
        }

        const std::string sidecarFilename = baseName + ".recipes.lua";
        const bool hasBindings = std::any_of(m_parts.begin(), m_parts.end(), [](const auto &part) {
            return part.recipeBinding_.has_value();
        });
        if (!hasBindings) {
            if (!transaction.removeFile(sidecarFilename)) {
                return {false, transaction.error()};
            }
        } else {
            const auto sidecarPath = transaction.stageFile(sidecarFilename);
            if (!sidecarPath) {
                return {false, transaction.error()};
            }
            std::ofstream sidecar(*sidecarPath, std::ios::trunc);
            if (!sidecar)
                return {false, "could not write recipe sidecar '" + sidecarFilename + "'"};
            sidecar << "return { version = 1, parts = {\n";
            sidecar << std::setprecision(9);
            for (const EditorPart &part : m_parts) {
                if (!part.recipeBinding_)
                    continue;
                const PartRecipeBinding &binding = *part.recipeBinding_;
                const auto recipe =
                    std::find_if(recipes.begin(), recipes.end(), [&](const auto &item) {
                        return item.name_ == binding.recipe_;
                    });
                if (recipe == recipes.end())
                    continue;
                sidecar << "  " << IRScript::luaTableKey(part.id_)
                        << " = { recipe = " << IRScript::luaStringLiteral(binding.recipe_)
                        << ", values = {";
                for (std::size_t i = 0; i < recipe->params_.size() && i < binding.values_.size();
                     ++i)
                    sidecar << (i == 0 ? " " : ", ")
                            << IRScript::luaTableKey(recipe->params_[i].name_) << " = "
                            << binding.values_[i];
                sidecar << " }, fallback = { " << static_cast<int>(binding.fallbackColor_.red_)
                        << ", " << static_cast<int>(binding.fallbackColor_.green_) << ", "
                        << static_cast<int>(binding.fallbackColor_.blue_) << ", "
                        << static_cast<int>(binding.fallbackColor_.alpha_) << " }, mask = {";
                for (const RecipeClassMaskEntry &entry : binding.mask_) {
                    sidecar << " { " << entry.local_.x << ", " << entry.local_.y << ", "
                            << entry.local_.z << ", "
                            << IRScript::luaStringLiteral(entry.className_) << " },";
                }
                sidecar << " } },\n";
            }
            sidecar << "} }\n";
            sidecar.close();
            if (!sidecar)
                return {false, "failed to write recipe sidecar '" + sidecarFilename + "'"};
        }
        const auto manifestPath = transaction.stageFile(baseName + ".prefab.lua");
        if (!manifestPath) {
            return {false, transaction.error()};
        }
        if (const std::optional<std::string> error =
                IRPrefab::Prefab::writeManifest(manifestPath->string(), description)) {
            return {false, *error};
        }
        if (!transaction.publish()) {
            return {false, transaction.error()};
        }
        for (const std::string &filename : optionalSidecars) {
            if (!transaction.publishOptionalFile(filename)) {
                IR_LOG_WARN("{}", transaction.error());
            }
        }
        return {true, {}};
    }

    // A failed load leaves the live scene as it was.
    EntitySceneResult load(
        IRScript::LuaScript &script,
        const std::string &dir,
        const std::string &baseName,
        const std::vector<ModuleRecipe> &recipes = {}
    ) {
        const std::string manifestPath = IRUtility::joinPath(dir, baseName, ".prefab.lua");
        IRPrefab::Prefab::ManifestResult manifest =
            IRPrefab::Prefab::readManifest(script, manifestPath);
        if (!manifest.ok()) {
            return {false, manifest.error_};
        }

        std::vector<std::pair<std::string, PartRecipeBinding>> stagedBindings;
        const std::string sidecarPath = IRUtility::joinPath(dir, baseName, ".recipes.lua");
        if (std::filesystem::is_regular_file(sidecarPath)) {
            sol::protected_function_result result =
                script.lua().safe_script_file(sidecarPath, sol::script_pass_on_error);
            if (!result.valid()) {
                const sol::error error = result;
                return {false, "recipe sidecar load failed: " + std::string(error.what())};
            }
            const sol::object returned = result;
            if (returned.get_type() != sol::type::table)
                return {false, "recipe sidecar must return a table"};
            const sol::table root = returned.as<sol::table>();
            const sol::optional<int> version = root["version"];
            const sol::object partsObject = root["parts"];
            if (!version || *version != 1 || partsObject.get_type() != sol::type::table)
                return {false, "recipe sidecar needs version 1 and a parts table"};
            const sol::table parts = partsObject.as<sol::table>();
            for (const auto &partEntry : parts) {
                const sol::optional<std::string> partId =
                    partEntry.first.as<sol::optional<std::string>>();
                if (!partId || partEntry.second.get_type() != sol::type::table)
                    continue;
                const sol::table stored = partEntry.second.as<sol::table>();
                const sol::optional<std::string> recipeName = stored["recipe"];
                const auto recipe =
                    recipeName ? std::find_if(
                                     recipes.begin(),
                                     recipes.end(),
                                     [&](const auto &item) { return item.name_ == *recipeName; }
                                 )
                               : recipes.end();
                if (recipe == recipes.end()) {
                    IR_LOG_WARN(
                        "Recipe binding for part '{}' dropped: recipe '{}' is not registered",
                        *partId,
                        recipeName.value_or("<missing>")
                    );
                    continue;
                }
                PartRecipeBinding binding;
                binding.recipe_ = *recipeName;
                const sol::object valuesObject = stored["values"];
                const sol::table values = valuesObject.get_type() == sol::type::table
                                              ? valuesObject.as<sol::table>()
                                              : script.lua().create_table();
                for (const RecipeParam &param : recipe->params_)
                    binding.values_.push_back(values.get_or(param.name_, param.default_));
                const sol::object fallbackObject = stored["fallback"];
                if (fallbackObject.get_type() == sol::type::table) {
                    const sol::table fallback = fallbackObject.as<sol::table>();
                    binding.fallbackColor_ = IRMath::Color{
                        static_cast<std::uint8_t>(fallback.get_or(1, 255)),
                        static_cast<std::uint8_t>(fallback.get_or(2, 255)),
                        static_cast<std::uint8_t>(fallback.get_or(3, 255)),
                        static_cast<std::uint8_t>(fallback.get_or(4, 255))
                    };
                }
                const sol::object maskObject = stored["mask"];
                if (maskObject.get_type() == sol::type::table) {
                    const sol::table mask = maskObject.as<sol::table>();
                    for (std::size_t i = 1; i <= mask.size(); ++i) {
                        const sol::object entryObject = mask[i];
                        if (entryObject.get_type() != sol::type::table)
                            continue;
                        const sol::table entry = entryObject.as<sol::table>();
                        const sol::optional<std::string> className = entry[4];
                        if (!className || std::find(
                                              recipe->classes_.begin(),
                                              recipe->classes_.end(),
                                              *className
                                          ) == recipe->classes_.end()) {
                            IR_LOG_WARN(
                                "Recipe binding for part '{}' dropped an unknown class",
                                *partId
                            );
                            continue;
                        }
                        binding.mask_.push_back(
                            {IRMath::ivec3(
                                 entry.get_or(1, 0),
                                 entry.get_or(2, 0),
                                 entry.get_or(3, 0)
                             ),
                             *className}
                        );
                    }
                }
                stagedBindings.emplace_back(*partId, std::move(binding));
            }
        }

        std::vector<std::optional<IRAsset::DenseVoxelSet>> stagedVoxelSets;
        stagedVoxelSets.reserve(manifest.description_->parts_.size());
        for (const IRPrefab::Prefab::PrefabPartDescription &description :
             manifest.description_->parts_) {
            if (description.shape_) {
                stagedVoxelSets.emplace_back(std::nullopt);
                continue;
            }
            if (description.voxelRef_.empty()) {
                return {false, "part '" + description.id_ + "' needs voxel_ref or shape"};
            }
            auto loaded = IRAsset::loadDenseVoxelSet(description.voxelRef_);
            if (!loaded.ok()) {
                return {false, "failed to load voxel part '" + description.id_ + "'"};
            }
            const IRAsset::DenseVoxelSet &dense = loaded.value_.dense_;
            const IRMath::ivec3 size = dense.boundsMax_ - dense.boundsMin_;
            if (description.rotationMode_ == IRComponents::RotationMode::DETACHED_REVOXELIZE &&
                !boxIsCenteredOnOrigin(
                    anchoredLocalOrigin(description.anchor_, dense.boundsMin_, size),
                    size
                )) {
                return {
                    false,
                    "part '" + description.id_ +
                        "' asks for DETACHED_REVOXELIZE but its voxels are not centred on its "
                        "translation"
                };
            }
            stagedVoxelSets.emplace_back(std::move(loaded.value_.dense_));
        }

        // The replacement is built beside the live scene and takes its place
        // only once every component factory has run: reading the manifest
        // proves each factory exists, not that it accepts its fields.
        const IREntity::EntityId stagedRoot = createRoot();
        std::vector<EditorPart> stagedParts;
        stagedParts.reserve(manifest.description_->parts_.size());
        int stagedNextPartId = 0;
        for (std::size_t i = 0; i < manifest.description_->parts_.size(); ++i) {
            const IRPrefab::Prefab::PrefabPartDescription &description =
                manifest.description_->parts_[i];
            IREntity::EntityId entity = IREntity::kNullEntity;
            EditorPartKind kind = EditorPartKind::VOXEL_SET;
            if (description.shape_) {
                IRComponents::C_ShapeDescriptor shape{
                    description.shape_->type_,
                    description.shape_->params_,
                    description.shape_->color_
                };
                shape.flags_ = description.shape_->flags_;
                entity = IREntity::createEntity(
                    description.transform_,
                    shape,
                    IRComponents::C_RotationMode{description.rotationMode_}
                );
                kind = EditorPartKind::SHAPE;
            } else {
                entity = IREntity::createEntity(
                    description.transform_,
                    IRPrefab::DenseVoxel::toComponent(*stagedVoxelSets[i], description.anchor_),
                    IRComponents::C_RotationMode{description.rotationMode_}
                );
            }
            IREntity::setParent(entity, stagedRoot);
            stagedParts.push_back(
                EditorPart{
                    entity,
                    description.id_,
                    kind,
                    description.rotationMode_,
                    description.canvasSize_,
                    description.lodMin_,
                    description.lodMax_,
                    description.resident_
                }
            );
            stagedParts.back().parentId_ = description.parentId_;
            const auto binding =
                std::find_if(stagedBindings.begin(), stagedBindings.end(), [&](const auto &entry) {
                    return entry.first == description.id_;
                });
            if (binding != stagedBindings.end())
                stagedParts.back().recipeBinding_ = binding->second;
            applyBand(stagedParts.back());
            applyTierOverride(entity);
            stageRotationModeReconcile(entity, description.rotationMode_, description.canvasSize_);
            const std::string prefix = "part_";
            if (description.id_.starts_with(prefix)) {
                const std::string_view suffix =
                    std::string_view(description.id_).substr(prefix.size());
                int numericId = 0;
                const auto parsed =
                    std::from_chars(suffix.data(), suffix.data() + suffix.size(), numericId);
                if (parsed.ec == std::errc{} && parsed.ptr == suffix.data() + suffix.size()) {
                    stagedNextPartId = IRMath::max(stagedNextPartId, numericId + 1);
                }
            }
        }

        for (const EditorPart &part : stagedParts) {
            if (part.parentId_.empty())
                continue;
            const auto parent =
                std::find_if(stagedParts.begin(), stagedParts.end(), [&](const auto &candidate) {
                    return candidate.id_ == part.parentId_;
                });
            IREntity::setParent(part.entity_, parent->entity_);
        }

        std::string componentErrors;
        std::vector<ComponentRecord> stagedRootComponents = restoreComponents(
            script,
            stagedRoot,
            manifest.description_->components_,
            componentErrors
        );
        for (std::size_t i = 0; i < stagedParts.size(); ++i) {
            stagedParts[i].components_ = restoreComponents(
                script,
                stagedParts[i].entity_,
                manifest.description_->parts_[i].components_,
                componentErrors
            );
        }
        if (!componentErrors.empty()) {
            IREntity::destroyTree(stagedRoot);
            return {false, componentErrors};
        }

        clear();
        m_root = stagedRoot;
        m_rootComponents = std::move(stagedRootComponents);
        m_parts = std::move(stagedParts);
        m_nextPartId = stagedNextPartId;
        select(0, false);
        return {true, {}};
    }

  private:
    IRMath::SQT authoredTransform(const std::string &id) const {
        std::vector<IREntity::EntityId> chain;
        for (const EditorPart *part = id.empty() ? nullptr : findPart(id); part;
             part = part->parentId_.empty() ? nullptr : findPart(part->parentId_)) {
            chain.push_back(part->entity_);
        }
        const auto &rootLocal = IREntity::getComponent<IRComponents::C_LocalTransform>(m_root);
        IRMath::SQT world{rootLocal.scale_, rootLocal.rotation_, rootLocal.translation_};
        for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
            const auto &local = IREntity::getComponent<IRComponents::C_LocalTransform>(*it);
            world = IRMath::sqtCompose(world, {local.scale_, local.rotation_, local.translation_});
        }
        return world;
    }

    static std::vector<IRPrefab::Prefab::PrefabComponentDescription>
    describeComponents(const std::vector<ComponentRecord> &records) {
        std::vector<IRPrefab::Prefab::PrefabComponentDescription> described;
        described.reserve(records.size());
        for (const ComponentRecord &record : records)
            described.push_back({record.name_, componentLiteral(record)});
        return described;
    }

    // Applies @p described to @p entity and returns the records that attached;
    // each one that did not appends its reason to @p errors.
    static std::vector<ComponentRecord> restoreComponents(
        IRScript::LuaScript &script,
        IREntity::EntityId entity,
        const std::vector<IRPrefab::Prefab::PrefabComponentDescription> &described,
        std::string &errors
    ) {
        std::vector<ComponentRecord> records;
        records.reserve(described.size());
        for (const IRPrefab::Prefab::PrefabComponentDescription &component : described) {
            ComponentRecord record = makeComponentRecord(script, component.name_);
            if (auto error = applyComponentLiteral(script, entity, record, component.fields_)) {
                errors += (errors.empty() ? "" : "; ") + *error;
                continue;
            }
            records.push_back(std::move(record));
        }
        return records;
    }

    IREntity::EntityId createRoot() const {
        const IREntity::EntityId root =
            IREntity::createEntity(IRComponents::C_LocalTransform{IRMath::vec3(0.0f)});
        applyTierOverride(root);
        return root;
    }

    IREntity::EntityId appendPart(IREntity::EntityId entity, std::string id, EditorPartKind kind) {
        IREntity::setParent(entity, m_root);
        m_parts.push_back(EditorPart{entity, std::move(id), kind});
        applyTierOverride(entity);
        select(static_cast<int>(m_parts.size()) - 1, false);
        return entity;
    }

    static void applyBand(const EditorPart &part) {
        applyBand(part.entity_, part.kind_, part.lodMin_, part.lodMax_);
    }

    static void applyBand(
        IREntity::EntityId entity,
        EditorPartKind kind,
        IRRender::LodLevel lodMin,
        IRRender::LodLevel lodMax
    ) {
        if (kind == EditorPartKind::SHAPE) {
            auto &shape = IREntity::getComponent<IRComponents::C_ShapeDescriptor>(entity);
            shape.lodMin_ = lodMin;
            shape.lodMax_ = lodMax;
            return;
        }
        auto &set = IREntity::getComponent<IRComponents::C_VoxelSetNew>(entity);
        set.lodMin_ = lodMin;
        set.lodMax_ = lodMax;
    }

    static void stageRotationModeReconcile(
        IREntity::EntityId entity, IRComponents::RotationMode mode, IRMath::ivec2 canvasSize
    ) {
        IREntity::getEntityManager().stageStructuralChange([entity, mode, canvasSize]() {
            if (IREntity::entityExists(entity)) {
                IRPrefab::RotationMode::setMode(entity, mode, {}, canvasSize);
            }
        });
    }

    void applyTierOverride(IREntity::EntityId entity) const {
        if (m_tierOverride) {
            IREntity::setComponent(entity, IRComponents::C_LodTierOverride{*m_tierOverride});
        } else if (IREntity::getComponentOptional<IRComponents::C_LodTierOverride>(entity)) {
            IREntity::removeComponent<IRComponents::C_LodTierOverride>(entity);
        }
    }

    // A flush drains removals before sets, so stage at most one change per
    // entity between flushes.
    void stageTierOverride(IREntity::EntityId entity) const {
        if (m_tierOverride) {
            IREntity::setComponentDeferred(
                entity,
                IRComponents::C_LodTierOverride{*m_tierOverride}
            );
        } else {
            IREntity::removeComponentDeferred<IRComponents::C_LodTierOverride>(entity);
        }
    }

    void destroySelectionGizmos() const {
        if (selectedEntity() == IREntity::kNullEntity) {
            return;
        }
        IRPrefab::Gizmo::destroyForAnchor(selectedEntity());
    }

    IREntity::EntityId m_root = IREntity::kNullEntity;
    std::vector<ComponentRecord> m_rootComponents;
    IREntity::EntityId m_previewEntity = IREntity::kNullEntity;
    IREntity::EntityId m_previewSourceEntity = IREntity::kNullEntity;
    std::vector<EditorPart> m_parts;
    int m_selected = -1;
    int m_nextPartId = 0;
    std::optional<IRRender::LodLevel> m_tierOverride;
    int m_nextGroupId = 1;
};

} // namespace IRVoxelEditor

#endif /* IR_VOXEL_EDITOR_ENTITY_SCENE_H */
