#include "panels.hpp"
#include "../tools/tools.hpp"

#include "../editor_picking.hpp"
#include "../recipe_reapply.hpp"
#include "../recipes_panel.hpp"

#include <irreden/ir_render.hpp>
#include <irreden/common/rotation_mode.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/render/gizmo.hpp>
#include <irreden/render/widgets.hpp>

#include <algorithm>

using namespace IRComponents;
using namespace IRMath;

namespace IRVoxelEditor {

void destroyWidgetPager(
    IREntity::EntityId &previous, IREntity::EntityId &next, IREntity::EntityId &label
) {
    for (IREntity::EntityId *pager : {&previous, &next, &label}) {
        if (*pager != IREntity::kNullEntity)
            IREntity::destroyEntity(*pager);
        *pager = IREntity::kNullEntity;
    }
}

static void destroyRecipePager(EditorState &editor) {
    destroyWidgetPager(
        editor.recipePagePrevBtn_,
        editor.recipePageNextBtn_,
        editor.recipePageLabel_
    );
}

// The step a RECIPES slider nudges and Ctrl-snaps by for @p param: the
// declared lattice, one unit for an INT, else the slider default of a
// hundredth of the range.
static float recipeParamSliderStep(const RecipeParam &param) {
    if (param.step_)
        return *param.step_;
    if (param.type_ == RecipeParamType::INT)
        return 1.0f;
    return (param.max_ - param.min_) / 100.0f;
}

static void bindRecipeSliders(EditorState &editor) {
    const std::vector<ModuleRecipe> &recipes = editor.moduleHost_.recipes();
    const bool valid =
        editor.slidersRecipe_ >= 0 && editor.slidersRecipe_ < static_cast<int>(recipes.size());
    const int first = editor.recipeParamPage_ * kRecipeParamRowsPerPage;
    for (int i = 0; i < kRecipeParamRowsPerPage; ++i) {
        auto &slider = IREntity::getComponent<C_WidgetSlider>(editor.recipeSliders_[i]);
        const bool used =
            valid &&
            first + i < static_cast<int>(
                            recipes[static_cast<std::size_t>(editor.slidersRecipe_)].params_.size()
                        );
        if (used) {
            const RecipeParam &param = recipes[static_cast<std::size_t>(editor.slidersRecipe_)]
                                           .params_[static_cast<std::size_t>(first + i)];
            slider.label_ = param.name_;
            slider.minValue_ = param.min_;
            slider.maxValue_ = param.max_;
            slider.step_ = recipeParamSliderStep(param);
            IRPrefab::Widget::setSliderValue(
                slider,
                editor.recipeParamValues_[static_cast<std::size_t>(first + i)]
            );
        } else {
            slider.label_.clear();
            slider.minValue_ = 0.0f;
            slider.maxValue_ = 1.0f;
            slider.currentValue_ = 0.0f;
        }
        IRPrefab::Widget::setDisabled(editor.recipeSliders_[i], !used);
    }
}

// Copies the visible rows into the full value vector, snapping a stepped
// FLOAT row's slider onto its lattice first so the readout, the vector and
// APPLY hold the same value whatever moved the thumb.
static void syncVisibleRecipeSliderValues(EditorState &editor) {
    if (editor.slidersRecipe_ < 0 ||
        editor.slidersRecipe_ >= static_cast<int>(editor.moduleHost_.recipes().size()))
        return;
    const std::vector<RecipeParam> &params =
        editor.moduleHost_.recipes()[static_cast<std::size_t>(editor.slidersRecipe_)].params_;
    const int first = editor.recipeParamPage_ * kRecipeParamRowsPerPage;
    for (int i = 0; i < kRecipeParamRowsPerPage &&
                    first + i < static_cast<int>(editor.recipeParamValues_.size());
         ++i) {
        const std::size_t index = static_cast<std::size_t>(first + i);
        auto &slider = IREntity::getComponent<C_WidgetSlider>(editor.recipeSliders_[i]);
        slider.currentValue_ = recipeParamLatticeValue(params[index], slider.currentValue_);
        editor.recipeParamValues_[index] = slider.currentValue_;
    }
}

// Points the parameter sliders at recipe @p recipeIndex and seeds its complete
// value vector from the recipe defaults. -1 disables all rows.
void configureRecipeSliders(EditorState &editor, int recipeIndex) {
    destroyRecipePager(editor);
    editor.slidersRecipe_ = recipeIndex;
    editor.recipeParamPage_ = 0;
    editor.recipeParamValues_.clear();
    const std::vector<ModuleRecipe> &recipes = editor.moduleHost_.recipes();
    if (recipeIndex >= 0 && recipeIndex < static_cast<int>(recipes.size())) {
        const ModuleRecipe &recipe = recipes[static_cast<std::size_t>(recipeIndex)];
        for (const RecipeParam &param : recipe.params_)
            editor.recipeParamValues_.push_back(param.default_);
        const int pageCount = recipeParamPageCount(static_cast<int>(recipe.params_.size()));
        if (pageCount > 1) {
            editor.recipePagePrevBtn_ =
                IRPrefab::Widget::makeButton(kRecipePagePrevPos, kRecipePageButtonSize, "<");
            editor.recipePageNextBtn_ =
                IRPrefab::Widget::makeButton(kRecipePageNextPos, kRecipePageButtonSize, ">");
            editor.recipePageLabel_ =
                IRPrefab::Widget::makeLabel(kRecipePageLabelPos, "1/" + std::to_string(pageCount));
            IRPrefab::Widget::setDisabled(editor.recipePagePrevBtn_, true);
        }
    }
    editor.docks_.attach("recipes", editor.recipePagePrevBtn_);
    editor.docks_.attach("recipes", editor.recipePageNextBtn_);
    editor.docks_.attach("recipes", editor.recipePageLabel_);
    bindRecipeSliders(editor);
}

// The registered recipe @p binding names, with its index, or null.
static const ModuleRecipe *
bindingRecipe(const EditorState &editor, const PartRecipeBinding &binding, std::size_t &index) {
    const auto &recipes = editor.moduleHost_.recipes();
    const auto found = std::find_if(recipes.begin(), recipes.end(), [&](const auto &recipe) {
        return recipe.name_ == binding.recipe_;
    });
    if (found == recipes.end())
        return nullptr;
    index = static_cast<std::size_t>(found - recipes.begin());
    return &*found;
}

const ModuleRecipe *
boundRecipe(const EditorState &editor, const EditorPart &part, std::size_t &index) {
    return part.recipeBinding_ ? bindingRecipe(editor, *part.recipeBinding_, index) : nullptr;
}

static void
syncRecipeSliders(EditorState &editor, const PartRecipeBinding &binding, RecipeSliderSync sync) {
    if (sync == RecipeSliderSync::NONE || editor.recipesPanel_ == IREntity::kNullEntity)
        return;
    std::size_t recipeIndex = 0;
    const ModuleRecipe *recipeDefinition = bindingRecipe(editor, binding, recipeIndex);
    if (recipeDefinition == nullptr)
        return;
    const int recipe = static_cast<int>(recipeIndex);
    if (sync == RecipeSliderSync::IF_SHOWN && editor.slidersRecipe_ != recipe)
        return;
    // updateRecipesPanel resets the sliders whenever the list selection and
    // editor.slidersRecipe_ differ, so both move together.
    IRPrefab::Widget::setListSelectedIndex(editor.recipeList_, recipe);
    if (editor.slidersRecipe_ != recipe)
        configureRecipeSliders(editor, recipe);
    editor.recipeParamValues_.clear();
    editor.recipeParamValues_.reserve(recipeDefinition->params_.size());
    for (std::size_t i = 0; i < recipeDefinition->params_.size(); ++i) {
        editor.recipeParamValues_.push_back(
            i < binding.values_.size() ? binding.values_[i] : recipeDefinition->params_[i].default_
        );
    }
    bindRecipeSliders(editor);
}

// Sets the binding of the part whose id is @p partId, if it still exists, and
// re-places the handles. The sliders follow only for the selected part.
void setPartBinding(
    EditorState &editor,
    const std::string &partId,
    const std::optional<PartRecipeBinding> &binding,
    RecipeSliderSync sync
) {
    EditorPart *part = editor.entityScene_.findPart(partId);
    if (part == nullptr)
        return;
    part->recipeBinding_ = binding;
    if (binding && part == editor.entityScene_.selectedPart())
        syncRecipeSliders(editor, *binding, sync);
    refreshRecipeHandles(editor);
}

// Recipe @p recipeIndex's in-bounds cells in @p set at @p values under
// @p mask, or false with the failure logged.
bool evaluateRecipeCells(
    EditorState &editor,
    std::size_t recipeIndex,
    const std::vector<float> &values,
    const std::vector<RecipeClassMaskEntry> &mask,
    const C_VoxelSetNew &set,
    std::vector<RecipeCell> &cells
) {
    std::string error;
    if (!editor.moduleHost_.evaluate(recipeIndex, values, set.size_, mask, cells, error)) {
        IR_LOG_ERROR("Recipe evaluation failed: {}", error);
        return false;
    }
    std::erase_if(cells, [&set](const RecipeCell &cell) {
        const ivec3 local = cell.local_;
        return local.x < 0 || local.x >= set.size_.x || local.y < 0 || local.y >= set.size_.y ||
               local.z < 0 || local.z >= set.size_.z;
    });
    return true;
}

// Replaces the cells @p binding's recipe makes at its values with the ones it
// makes at @p newValues, in the pending stroke: a cell only the old values
// made is cleared, and every new cell is written with the colour rule of the
// APPLY that bound it. Resyncs the set, so a held drag shows each frame's shape.
static bool reapplyRecipe(
    EditorState &editor,
    IREntity::EntityId voxelSetEntity,
    std::size_t recipeIndex,
    const PartRecipeBinding &binding,
    const std::vector<float> &newValues
) {
    auto &set = IREntity::getComponent<C_VoxelSetNew>(voxelSetEntity);
    std::vector<RecipeCell> oldCells;
    std::vector<RecipeCell> newCells;
    if (!evaluateRecipeCells(editor, recipeIndex, binding.values_, binding.mask_, set, oldCells) ||
        !evaluateRecipeCells(editor, recipeIndex, newValues, binding.mask_, set, newCells))
        return false;
    const auto edits = planRecipeReapply(
        oldCells,
        newCells,
        set.authoredRecords(),
        set.size_,
        binding.fallbackColor_,
        binding.fallbackColor_
    );
    if (!edits)
        return false;
    for (const RecipeReapplyEdit &edit : *edits)
        applyEditRaw(
            editor,
            voxelSetEntity,
            set,
            edit.local_,
            edit.flat_,
            edit.place_,
            edit.color_,
            0
        );
    set.resyncAfterAuthoredEdits();
    return true;
}

// Recipe handles: drawn for the selected part's binding while transform mode
// is on. A handle is a gizmo handle GIZMO_DRAG never drags (null anchor);
// GIZMO_HOVER flags it from the entity-id readback and updateRecipeHandleDrag
// runs the gesture.
constexpr Color kRecipeHandleColor{235, 90, 200, 255};

static void setPartGizmoClearance(IREntity::EntityId part, float clearance) {
    IREntity::forEachComponent<C_GizmoHandle>([&](IREntity::EntityId, C_GizmoHandle &handle) {
        if (handle.anchorEntity_ == part)
            handle.viewClearance_ = clearance;
    });
}

const EditorPart *recipeHandlePart(const EditorState &editor) {
    for (const EditorPart &part : editor.entityScene_.parts()) {
        if (part.entity_ == editor.recipeHandles_.part_)
            return &part;
    }
    return nullptr;
}

// Ends the drag in progress, committing what it changed as one undo record.
void endRecipeHandleDrag(EditorState &editor) {
    RecipeHandleState &state = editor.recipeHandles_;
    if (state.dragHandle_ < 0)
        return;
    const int handle = state.dragHandle_;
    state.dragHandle_ = -1;
    const EditorPart *part = editor.entityScene_.findPart(state.dragPartId_);
    if (part == nullptr || !part->recipeBinding_) {
        editor.pendingStroke_.clear();
        return;
    }
    const PartRecipeBinding after = *part->recipeBinding_;
    std::size_t recipeIndex = 0;
    const ModuleRecipe *recipe = bindingRecipe(editor, after, recipeIndex);
    if (recipe == nullptr || recipeIndex != state.recipe_) {
        editor.pendingStroke_.clear();
        return;
    }
    const RecipeHandle &declared = recipe->handles_[static_cast<std::size_t>(handle)];
    IR_LOG_INFO(
        "recipe_handle_released handle={} raw=({:.3f},{:.3f},{:.3f})",
        declared.name_,
        state.dragRawPoint_.x,
        state.dragRawPoint_.y,
        state.dragRawPoint_.z
    );
    if (after.values_ == state.pressValues_ && editor.pendingStroke_.empty())
        return;
    PartRecipeBinding before = after;
    before.values_ = state.pressValues_;
    commitStroke(
        editor,
        true,
        RecipeBindingChange{state.dragPartId_, std::move(before), after, RecipeSliderSync::IF_SHOWN}
    );
}

void destroyRecipeHandles(EditorState &editor) {
    endRecipeHandleDrag(editor);
    for (IREntity::EntityId entity : editor.recipeHandles_.entities_) {
        if (entity != IREntity::kNullEntity)
            IREntity::destroyEntity(entity);
    }
    if (const EditorPart *part = recipeHandlePart(editor))
        setPartGizmoClearance(part->entity_, editor.entityScene_.partViewClearance(*part));
    editor.recipeHandles_.entities_.clear();
    editor.recipeHandles_.points_.clear();
    editor.recipeHandles_.part_ = IREntity::kNullEntity;
}

static IREntity::EntityId spawnRecipeHandle(int index) {
    const IREntity::EntityId handle = IRPrefab::Gizmo::createJointMarker();
    auto &gizmo = IREntity::getComponent<C_GizmoHandle>(handle);
    gizmo.baseColor_ = kRecipeHandleColor;
    IREntity::getComponent<C_ShapeDescriptor>(handle).color_ = kRecipeHandleColor;
    // placeRecipeHandles writes the clearance every frame; the modifier
    // carries its displacement.
    IREntity::setComponent(handle, C_Modifiers{});
    IREntity::setComponent(handle, C_EditorRecipeHandle{index});
    return handle;
}

// True when @p part's set holds its authored cells, so a re-apply can rewrite
// them in place. A GRID part re-voxelizes its span under any turn or scale;
// the DETACHED modes turn the part's canvas instead.
static bool partCellsEditableInPlace(const EditorPart &part) {
    return part.mode_ != RotationMode::GRID ||
           IRPrefab::GridRotation::isIdentityTransform(
               IREntity::getComponent<C_WorldTransform>(part.entity_)
           );
}

// The recipe whose handles the selected part shows, with its index, or null:
// in transform mode, on a recipe-bound voxel part whose cells a drag can
// rewrite in place.
static const ModuleRecipe *
shownHandleRecipe(EditorState &editor, const EditorPart *&part, std::size_t &recipeIndex) {
    part = editor.entitySceneMode_ ? editor.entityScene_.selectedPart() : nullptr;
    if (!editor.transformMode_ || part == nullptr || part->kind_ != EditorPartKind::VOXEL_SET ||
        !partCellsEditableInPlace(*part))
        return nullptr;
    const ModuleRecipe *recipe = boundRecipe(editor, *part, recipeIndex);
    return recipe != nullptr && !recipe->handles_.empty() ? recipe : nullptr;
}

void refreshRecipeHandles(EditorState &editor) {
    const EditorPart *part = nullptr;
    std::size_t recipeIndex = 0;
    const ModuleRecipe *bound = shownHandleRecipe(editor, part, recipeIndex);
    if (bound == nullptr) {
        destroyRecipeHandles(editor);
        return;
    }
    const PartRecipeBinding &binding = *part->recipeBinding_;
    const ModuleRecipe &recipe = *bound;
    if (editor.recipeHandles_.part_ != part->entity_ ||
        editor.recipeHandles_.recipe_ != recipeIndex) {
        destroyRecipeHandles(editor);
        editor.recipeHandles_.part_ = part->entity_;
        editor.recipeHandles_.recipe_ = recipeIndex;
        editor.recipeHandles_.entities_.assign(recipe.handles_.size(), IREntity::kNullEntity);
        editor.recipeHandles_.points_.assign(recipe.handles_.size(), vec3(0.0f));
    }
    const ivec3 size = IREntity::getComponent<C_VoxelSetNew>(part->entity_).size_;
    for (std::size_t i = 0; i < recipe.handles_.size(); ++i) {
        IREntity::EntityId &entity = editor.recipeHandles_.entities_[i];
        std::string error;
        if (!editor.moduleHost_.evaluateHandleAt(
                recipeIndex,
                i,
                binding.values_,
                size,
                editor.recipeHandles_.points_[i],
                error
            )) {
            IR_LOG_ERROR("Recipe handle not placed: {}", error);
            if (entity != IREntity::kNullEntity)
                IREntity::destroyEntity(entity);
            entity = IREntity::kNullEntity;
            continue;
        }
        if (entity == IREntity::kNullEntity)
            entity = spawnRecipeHandle(static_cast<int>(i));
    }
}

// Seats each handle on its point and sets the view clearances that order the
// drawing: every handle in front of all of its part's content, and the part's
// own gizmo in front of every handle on any pixel they share.
//
// With C the part's clearance and d a handle's distance from the part's
// pivot, a handle cleared by d + C has no point behind the pivot's depth + C.
// GIZMO_SCREEN_SPACE_SIZE rounds a clearance plus the handle's radius r up to
// whole view-diagonal steps s, so no point of the handle is nearer than
// 2d + C + 2r + s; a gizmo cleared by more than that is in front of it.
static void placeRecipeHandles(EditorState &editor) {
    const EditorPart *part = recipeHandlePart(editor);
    if (part == nullptr)
        return;
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(part->entity_);
    const auto &world = IREntity::getComponent<C_WorldTransform>(part->entity_);
    const float partClearance = editor.entityScene_.partViewClearance(*part);
    const float zoom = IRMath::max(IRRender::getCameraZoom().x, 1e-3f);
    const float step = IRMath::sqrt(3.0f);
    float gizmoClearance = partClearance;
    for (std::size_t i = 0; i < editor.recipeHandles_.entities_.size(); ++i) {
        const IREntity::EntityId entity = editor.recipeHandles_.entities_[i];
        if (entity == IREntity::kNullEntity)
            continue;
        const vec3 point = voxelSetLocalToWorld(set, world, editor.recipeHandles_.points_[i]);
        const float reach = IRMath::length(point - world.translation_);
        IREntity::getComponent<C_LocalTransform>(entity).translation_ = point;
        auto &handle = IREntity::getComponent<C_GizmoHandle>(entity);
        handle.viewClearance_ = reach + partClearance;
        const float radius = handle.referenceParams_.x / zoom;
        gizmoClearance =
            IRMath::max(gizmoClearance, 2.0f * reach + partClearance + 2.0f * radius + step + 1.0f);
    }
    setPartGizmoClearance(part->entity_, gizmoClearance);
}

static void beginRecipeHandleDrag(EditorState &editor, int handle) {
    const EditorPart *part = recipeHandlePart(editor);
    if (part == nullptr || !part->recipeBinding_)
        return;
    RecipeHandleState &state = editor.recipeHandles_;
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(part->entity_);
    const vec3 point = voxelSetLocalToWorld(
        set,
        IREntity::getComponent<C_WorldTransform>(part->entity_),
        state.points_[static_cast<std::size_t>(handle)]
    );
    const vec3 canvasPoint = IRMath::rotateCardinalZ(
        point,
        IRMath::rasterYawCardinalIndex(IRPrefab::Camera::getRasterYaw())
    );
    state.dragHandle_ = handle;
    state.dragPartId_ = part->id_;
    state.pressValues_ = part->recipeBinding_->values_;
    state.dragPlaneDepth_ = canvasPoint.x + canvasPoint.y + canvasPoint.z;
}

// One drag frame: the cursor's point on the press plane, taken into the
// part's set frame and snapped to the cell lattice, goes to the handle's
// `drag` with the values the drag started from; a change of the clamped
// result re-applies the recipe and moves the sliders.
static void applyRecipeHandleDrag(EditorState &editor) {
    RecipeHandleState &state = editor.recipeHandles_;
    EditorPart *part = editor.entityScene_.findPart(state.dragPartId_);
    if (part == nullptr || !part->recipeBinding_)
        return;
    std::size_t recipeIndex = 0;
    if (boundRecipe(editor, *part, recipeIndex) == nullptr || recipeIndex != state.recipe_)
        return;
    PartRecipeBinding binding = *part->recipeBinding_;
    const auto &set = IREntity::getComponent<C_VoxelSetNew>(part->entity_);
    const std::optional<vec3> local = voxelSetWorldToLocal(
        set,
        IREntity::getComponent<C_WorldTransform>(part->entity_),
        IRRender::mouseWorldPos3DAtIsoDepthExact(state.dragPlaneDepth_)
    );
    if (!local)
        return;
    state.dragRawPoint_ = *local;
    std::vector<float> values;
    std::string error;
    if (!editor.moduleHost_.evaluateHandleDrag(
            recipeIndex,
            static_cast<std::size_t>(state.dragHandle_),
            state.pressValues_,
            set.size_,
            IRMath::roundVec3HalfUp(state.dragRawPoint_),
            values,
            error
        )) {
        IR_LOG_ERROR("Recipe handle drag ignored: {}", error);
        return;
    }
    if (values == binding.values_ ||
        !reapplyRecipe(editor, part->entity_, recipeIndex, binding, values))
        return;
    binding.values_ = std::move(values);
    setPartBinding(editor, state.dragPartId_, binding, RecipeSliderSync::REPOINT);
}

// Runs every frame after GIZMO_HOVER: a press on a hovered recipe handle in
// transform mode starts a drag, which lasts while the button is held.
static void updateRecipeHandleDrag(EditorState &editor) {
    if (editor.sculpt_.cameraInputBlocked_) {
        endRecipeHandleDrag(editor);
        placeRecipeHandles(editor);
        return;
    }
    RecipeHandleState &state = editor.recipeHandles_;
    // A turn, a scale or a mode switch can start or stop the selected part's
    // handles with no selection or binding change to refresh them.
    const EditorPart *shownPart = nullptr;
    std::size_t shownRecipe = 0;
    if ((shownHandleRecipe(editor, shownPart, shownRecipe) != nullptr) !=
        (state.part_ != IREntity::kNullEntity))
        refreshRecipeHandles(editor);
    const bool pressed = IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::PRESSED);
    const bool down =
        pressed || IRInput::checkKeyMouseButton(IRInput::kMouseButtonLeft, IRInput::HELD);
    if (state.dragHandle_ >= 0 && !down)
        endRecipeHandleDrag(editor);
    if (state.dragHandle_ < 0 && pressed && editor.transformMode_) {
        for (std::size_t i = 0; i < state.entities_.size(); ++i) {
            const IREntity::EntityId entity = state.entities_[i];
            if (entity != IREntity::kNullEntity &&
                IREntity::getComponent<C_GizmoHandle>(entity).hover_) {
                beginRecipeHandleDrag(editor, static_cast<int>(i));
                break;
            }
        }
    }
    if (state.dragHandle_ >= 0)
        applyRecipeHandleDrag(editor);
    placeRecipeHandles(editor);
}

// Evaluates recipe @p recipeIndex at the slider values and writes its cells
// into the editable set as one stroke, so one Ctrl+Z removes them all. Cells
// outside the set are skipped and counted. On an entity-scene part the APPLY
// also binds the part to the recipe at those values, and the undo record
// restores the binding it replaced.
static void applyRecipe(EditorState &editor, int recipeIndex) {
    if (editor.sceneVoxelSetEntity_ == IREntity::kNullEntity)
        return;
    const ModuleRecipe &recipe =
        editor.moduleHost_.recipes()[static_cast<std::size_t>(recipeIndex)];
    syncVisibleRecipeSliderValues(editor);
    std::vector<float> values = editor.recipeParamValues_;
    for (std::size_t i = 0; i < recipe.params_.size(); ++i) {
        if (recipe.params_[i].type_ == RecipeParamType::INT)
            values[i] = static_cast<float>(IRMath::roundHalfUp(values[i]));
        else
            values[i] = recipeParamLatticeValue(recipe.params_[i], values[i]);
    }
    auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.sceneVoxelSetEntity_);
    EditorPart *part = editor.entitySceneMode_ ? editor.entityScene_.selectedPart() : nullptr;
    const std::optional<PartRecipeBinding> beforeBinding =
        part != nullptr ? part->recipeBinding_ : std::nullopt;
    std::optional<PartRecipeBinding> afterBinding;
    if (part != nullptr && part->entity_ == editor.sceneVoxelSetEntity_) {
        PartRecipeBinding binding;
        binding.recipe_ = recipe.name_;
        binding.values_ = values;
        binding.fallbackColor_ = editor.palette_.color(editor.activeSwatchIdx_);
        if (beforeBinding && beforeBinding->recipe_ == recipe.name_)
            binding.mask_ = beforeBinding->mask_;
        afterBinding = std::move(binding);
    }
    std::vector<RecipeCell> cells;
    std::string error;
    if (!editor.moduleHost_.evaluate(
            static_cast<std::size_t>(recipeIndex),
            values,
            set.size_,
            afterBinding ? afterBinding->mask_ : std::vector<RecipeClassMaskEntry>{},
            cells,
            error
        )) {
        IR_LOG_ERROR("Recipe apply failed: {}", error);
        return;
    }
    const Color fallbackColor = editor.palette_.color(editor.activeSwatchIdx_);
    int written = 0;
    int skipped = 0;
    if (beforeBinding && afterBinding && beforeBinding->recipe_ == recipe.name_) {
        std::vector<RecipeCell> oldCells;
        if (!evaluateRecipeCells(
                editor,
                static_cast<std::size_t>(recipeIndex),
                beforeBinding->values_,
                beforeBinding->mask_,
                set,
                oldCells
            ))
            return;
        const auto edits = planRecipeReapply(
            oldCells,
            cells,
            set.authoredRecords(),
            set.size_,
            beforeBinding->fallbackColor_,
            fallbackColor
        );
        if (!edits)
            return;
        for (const RecipeReapplyEdit &edit : *edits) {
            applyEditRaw(
                editor,
                editor.sceneVoxelSetEntity_,
                set,
                edit.local_,
                edit.flat_,
                edit.place_,
                edit.color_,
                0
            );
            ++written;
        }
    } else {
        for (const RecipeCell &cell : cells) {
            const ivec3 local = cell.local_;
            if (local.x < 0 || local.x >= set.size_.x || local.y < 0 || local.y >= set.size_.y ||
                local.z < 0 || local.z >= set.size_.z) {
                ++skipped;
                continue;
            }
            const std::size_t flat =
                static_cast<std::size_t>(IRMath::index3DtoIndex1D(local, set.size_));
            applyEditRaw(
                editor,
                editor.sceneVoxelSetEntity_,
                set,
                local,
                flat,
                true,
                cell.color_.value_or(fallbackColor),
                0
            );
            ++written;
        }
    }
    if (part != nullptr && afterBinding) {
        const std::string partId = part->id_;
        commitStroke(editor, false, RecipeBindingChange{partId, beforeBinding, afterBinding});
        setPartBinding(editor, partId, afterBinding, RecipeSliderSync::NONE);
    } else {
        commitStroke(editor);
    }
    std::string valueText;
    for (std::size_t i = 0; i < values.size(); ++i)
        valueText +=
            (i == 0 ? "" : ",") + recipe.params_[i].name_ + "=" + std::to_string(values[i]);
    IR_LOG_INFO(
        "recipe_applied name={} values={} cells={} skipped={}",
        recipe.name_,
        valueText,
        written,
        skipped
    );
}

bool classPaintAppliesTo(const EditorState &editor, IREntity::EntityId entity) {
    if (!editor.classPaintMode_ || !editor.entitySceneMode_ || editor.activeSwatchIdx_ < 0)
        return false;
    const EditorPart *part = editor.entityScene_.selectedPart();
    if (part == nullptr || part->entity_ != entity || !part->recipeBinding_)
        return false;
    std::size_t recipeIndex = 0;
    const ModuleRecipe *recipe = boundRecipe(editor, *part, recipeIndex);
    return recipe != nullptr && editor.activeSwatchIdx_ < static_cast<int>(recipe->classes_.size());
}

void paintSelectedRecipeClass(EditorState &editor, ivec3 local) {
    EditorPart *part = editor.entityScene_.selectedPart();
    if (part == nullptr || !part->recipeBinding_)
        return;
    std::size_t recipeIndex = 0;
    const ModuleRecipe *recipe = boundRecipe(editor, *part, recipeIndex);
    if (recipe == nullptr || editor.activeSwatchIdx_ < 0 ||
        editor.activeSwatchIdx_ >= static_cast<int>(recipe->classes_.size()))
        return;

    const PartRecipeBinding before = *part->recipeBinding_;
    PartRecipeBinding after = before;
    const std::string &className =
        recipe->classes_[static_cast<std::size_t>(editor.activeSwatchIdx_)];
    auto entry = std::find_if(after.mask_.begin(), after.mask_.end(), [&](const auto &candidate) {
        return candidate.local_ == local;
    });
    if (entry == after.mask_.end())
        after.mask_.push_back({local, className});
    else
        entry->className_ = className;

    auto &set = IREntity::getComponent<C_VoxelSetNew>(part->entity_);
    std::vector<RecipeCell> oldCells;
    std::vector<RecipeCell> newCells;
    std::string error;
    if (!editor.moduleHost_
             .evaluate(recipeIndex, before.values_, set.size_, before.mask_, oldCells, error) ||
        !editor.moduleHost_
             .evaluate(recipeIndex, after.values_, set.size_, after.mask_, newCells, error)) {
        IR_LOG_ERROR("Class paint failed: {}", error);
        return;
    }
    auto cellAt = [](const std::vector<RecipeCell> &cells, ivec3 position) {
        return std::find_if(cells.begin(), cells.end(), [&](const auto &cell) {
            return cell.local_ == position;
        });
    };
    for (const RecipeCell &oldCell : oldCells) {
        if (cellAt(newCells, oldCell.local_) != newCells.end())
            continue;
        if (oldCell.local_.x < 0 || oldCell.local_.x >= set.size_.x || oldCell.local_.y < 0 ||
            oldCell.local_.y >= set.size_.y || oldCell.local_.z < 0 ||
            oldCell.local_.z >= set.size_.z)
            continue;
        const std::size_t flat =
            static_cast<std::size_t>(IRMath::index3DtoIndex1D(oldCell.local_, set.size_));
        applyEditRaw(
            editor,
            part->entity_,
            set,
            oldCell.local_,
            flat,
            false,
            after.fallbackColor_,
            0
        );
    }
    for (const RecipeCell &newCell : newCells) {
        const auto oldCell = cellAt(oldCells, newCell.local_);
        if (oldCell != oldCells.end() &&
            oldCell->color_.has_value() == newCell.color_.has_value()) {
            if (!oldCell->color_ ||
                oldCell->color_->toPackedRGBA() == newCell.color_->toPackedRGBA())
                continue;
        }
        if (newCell.local_.x < 0 || newCell.local_.x >= set.size_.x || newCell.local_.y < 0 ||
            newCell.local_.y >= set.size_.y || newCell.local_.z < 0 ||
            newCell.local_.z >= set.size_.z)
            continue;
        const std::size_t flat =
            static_cast<std::size_t>(IRMath::index3DtoIndex1D(newCell.local_, set.size_));
        applyEditRaw(
            editor,
            part->entity_,
            set,
            newCell.local_,
            flat,
            true,
            newCell.color_.value_or(after.fallbackColor_),
            0
        );
    }
    part->recipeBinding_ = after;
    commitStroke(editor, false, RecipeBindingChange{part->id_, before, after});
}

static void updateRecipesPanel(EditorState &editor) {
    if (editor.recipesPanel_ == IREntity::kNullEntity)
        return;
    const int selected = IRPrefab::Widget::listSelectedIndex(editor.recipeList_);
    if (selected != editor.slidersRecipe_)
        configureRecipeSliders(editor, selected);
    syncVisibleRecipeSliderValues(editor);
    if (editor.recipePageNextBtn_ != IREntity::kNullEntity) {
        const int pageCount =
            recipeParamPageCount(static_cast<int>(editor.recipeParamValues_.size()));
        const int page = IRMath::clamp(
            editor.recipeParamPage_ +
                (IRPrefab::Widget::wasClicked(editor.recipePageNextBtn_) ? 1 : 0) -
                (IRPrefab::Widget::wasClicked(editor.recipePagePrevBtn_) ? 1 : 0),
            0,
            pageCount - 1
        );
        if (page != editor.recipeParamPage_) {
            editor.recipeParamPage_ = page;
            bindRecipeSliders(editor);
            IRPrefab::Widget::setLabelText(
                editor.recipePageLabel_,
                std::to_string(page + 1) + "/" + std::to_string(pageCount)
            );
            IRPrefab::Widget::setDisabled(editor.recipePagePrevBtn_, page == 0);
            IRPrefab::Widget::setDisabled(editor.recipePageNextBtn_, page == pageCount - 1);
        }
    }
    if (selected >= 0 && IRPrefab::Widget::wasClicked(editor.recipeApplyBtn_))
        applyRecipe(editor, selected);
}

IRSystem::SystemId createRecipesSystem(EditorState &editor) {
    return IRSystem::createFrameSystem(
        "EditorRecipes",
        []() {},
        [&editor]() {
            if (authoringInteractionBlocked(editor))
                return;
            updateRecipesPanel(editor);
            updateComponentsPanel(editor);
        }
    );
}

IRSystem::SystemId createRecipeHandleSystem(EditorState &editor) {
    return IRSystem::createFrameSystem(
        "EditorRecipeHandles",
        []() {},
        [&editor]() {
            if (!authoringInteractionBlocked(editor))
                updateRecipeHandleDrag(editor);
        }
    );
}

} // namespace IRVoxelEditor
