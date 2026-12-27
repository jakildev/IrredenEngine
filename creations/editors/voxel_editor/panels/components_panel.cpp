#include "panels.hpp"

#include "../components_panel.hpp"
#include "../editor_typography.hpp"
#include "../recipes_panel.hpp"

#include <irreden/render/widgets.hpp>

using namespace IRComponents;
using namespace IRMath;

namespace IRVoxelEditor {

// What ATTACH targets: the root while ROOT is checked, else the selected part.
// Nullopt outside entity-scene mode or with no part selected.
static std::optional<int> componentTarget(const EditorState &editor) {
    if (!editor.entitySceneMode_ || !editor.entityScene_.active())
        return std::nullopt;
    if (IRPrefab::Widget::checkboxState(editor.componentRootToggle_))
        return kEntitySceneRootTarget;
    const int selected = editor.entityScene_.selectedIndex();
    return selected >= 0 ? std::optional<int>{selected} : std::nullopt;
}

static void destroyComponentFieldRows(EditorState &editor) {
    for (const ComponentFieldRow &row : editor.componentFieldRows_) {
        if (row.label_ != IREntity::kNullEntity)
            IREntity::destroyEntity(row.label_);
        if (row.input_ != IREntity::kNullEntity)
            IREntity::destroyEntity(row.input_);
    }
    editor.componentFieldRows_.clear();
    destroyWidgetPager(
        editor.componentPagePrevBtn_,
        editor.componentPageNextBtn_,
        editor.componentPageLabel_
    );
}

// Builds page editor.componentFieldPage_ of @p record's fields.
static void buildComponentFieldRows(EditorState &editor, const ComponentRecord &record) {
    if (record.source_ == ComponentSource::ENGINE) {
        ComponentFieldRow note;
        note.label_ = IRPrefab::Widget::makeLabel(
            ivec2(kComponentFieldLabelX, componentFieldRowY(0)),
            "NO FIELD REFLECTION"
        );
        editor.componentFieldRows_.push_back(note);
        ComponentFieldRow overrides;
        overrides.input_ = IRPrefab::Widget::makeTextInput(
            ivec2(kComponentFieldLabelX, componentFieldRowY(1)),
            kComponentOverridesInputSize,
            record.overrides_
        );
        editor.docks_.attach("components", overrides.label_);
        editor.docks_.attach("components", overrides.input_);
        editor.componentFieldRows_.push_back(overrides);
        return;
    }
    const int fieldCount = static_cast<int>(record.fields_.size());
    const int pageCount = componentFieldPageCount(fieldCount);
    const int first = editor.componentFieldPage_ * kComponentFieldRowsPerPage;
    const int last = IRMath::min(first + kComponentFieldRowsPerPage, fieldCount);
    for (int i = first; i < last; ++i) {
        const ComponentField &field = record.fields_[static_cast<std::size_t>(i)];
        const int rowY = componentFieldRowY(i - first);
        const ivec2 inputPos(kComponentFieldInputX, rowY);
        ComponentFieldRow row;
        row.field_ = i;
        row.label_ = IRPrefab::Widget::makeLabel(ivec2(kComponentFieldLabelX, rowY), field.name_);
        switch (field.type_) {
        case IRScript::LuaFieldType::BOOL:
            row.checkbox_ = true;
            row.input_ = IRPrefab::Widget::makeCheckbox(
                inputPos,
                ivec2(kComponentFieldInputSize.y),
                "",
                std::holds_alternative<bool>(field.value_) && std::get<bool>(field.value_)
            );
            break;
        case IRScript::LuaFieldType::FUNCTION:
        case IRScript::LuaFieldType::TABLE:
            editor.componentFieldRows_.push_back(row);
            row = ComponentFieldRow{};
            row.label_ = IRPrefab::Widget::makeLabel(
                inputPos,
                std::string("(") + IRScript::toString(field.type_) + ")"
            );
            break;
        default:
            row.input_ = IRPrefab::Widget::makeTextInput(
                inputPos,
                kComponentFieldInputSize,
                formatFieldValue(field.value_)
            );
            break;
        }
        editor.componentFieldRows_.push_back(row);
    }
    if (pageCount > 1) {
        editor.componentPagePrevBtn_ =
            IRPrefab::Widget::makeButton(kComponentPagePrevPos, kComponentButtonSize, "PREV");
        editor.componentPageNextBtn_ =
            IRPrefab::Widget::makeButton(kComponentPageNextPos, kComponentButtonSize, "NEXT");
        editor.componentPageLabel_ = IRPrefab::Widget::makeLabel(
            kComponentPageLabelPos,
            std::to_string(editor.componentFieldPage_ + 1) + "/" + std::to_string(pageCount)
        );
        IRPrefab::Widget::setDisabled(
            editor.componentPagePrevBtn_,
            editor.componentFieldPage_ == 0
        );
        IRPrefab::Widget::setDisabled(
            editor.componentPageNextBtn_,
            editor.componentFieldPage_ == pageCount - 1
        );
    }
}

// Applies what the author typed into @p row. Text the field's type cannot
// hold, or an apply the factory rejects, leaves the record as it was; the
// next sync puts its value back in the input.
static void commitComponentFieldText(
    EditorState &editor,
    const ComponentFieldRow &row,
    ComponentRecord &record,
    IREntity::EntityId entity
) {
    const std::string text = IRPrefab::Widget::textInputValue(row.input_);
    if (text.empty())
        return;
    IRScript::LuaScript &script = editor.moduleHost_.script();
    std::optional<std::string> error;
    if (row.field_ < 0) {
        error = applyComponentLiteral(script, entity, record, text);
    } else {
        ComponentRecord edited = record;
        ComponentField &field = edited.fields_[static_cast<std::size_t>(row.field_)];
        const std::optional<ComponentFieldValue> parsed = parseFieldText(field.type_, text);
        if (!parsed) {
            error = "'" + text + "' is not a " + IRScript::toString(field.type_);
        } else {
            field.value_ = *parsed;
            error = applyComponentRecord(script, entity, edited);
            if (!error)
                record = std::move(edited);
        }
    }
    if (error) {
        IR_LOG_WARN("Component field not set: {}", *error);
        return;
    }
    markDocumentEdited(editor);
    IR_LOG_INFO("component_field_set name={} value={}", record.name_, componentLiteral(record));
}

// Keeps each field widget showing its record value, except a text input
// being typed into: focusing one clears it for the new value, and losing
// focus (Enter, or a click elsewhere) commits it.
static void
syncComponentFieldRows(EditorState &editor, ComponentRecord &record, IREntity::EntityId entity) {
    for (ComponentFieldRow &row : editor.componentFieldRows_) {
        if (row.input_ == IREntity::kNullEntity)
            continue;
        if (row.checkbox_) {
            if (IRPrefab::Widget::wasClicked(row.input_)) {
                ComponentRecord edited = record;
                edited.fields_[static_cast<std::size_t>(row.field_)].value_ =
                    IRPrefab::Widget::checkboxState(row.input_);
                if (auto error = applyComponentRecord(editor.moduleHost_.script(), entity, edited))
                    IR_LOG_WARN("Component field not set: {}", *error);
                else {
                    record = std::move(edited);
                    markDocumentEdited(editor);
                }
            }
            const ComponentFieldValue &value =
                record.fields_[static_cast<std::size_t>(row.field_)].value_;
            IRPrefab::Widget::setCheckboxState(
                row.input_,
                std::holds_alternative<bool>(value) && std::get<bool>(value)
            );
            continue;
        }
        const bool focused = IREntity::getComponent<C_WidgetState>(row.input_).focused_;
        if (focused && !row.wasFocused_)
            IRPrefab::Widget::setTextInputValue(row.input_, "");
        else if (!focused && row.wasFocused_)
            commitComponentFieldText(editor, row, record, entity);
        row.wasFocused_ = focused;
        if (focused)
            continue;
        const std::string shown =
            row.field_ < 0
                ? record.overrides_
                : formatFieldValue(record.fields_[static_cast<std::size_t>(row.field_)].value_);
        if (IRPrefab::Widget::textInputValue(row.input_) != shown)
            IRPrefab::Widget::setTextInputValue(row.input_, shown);
    }
}

void updateComponentsPanel(EditorState &editor) {
    if (editor.componentsPanel_ == IREntity::kNullEntity)
        return;
    const int row = IRPrefab::Widget::listSelectedIndex(editor.componentList_);
    const std::string *name = row >= 0 && row < static_cast<int>(editor.componentNames_.size())
                                  ? &editor.componentNames_[static_cast<std::size_t>(row)]
                                  : nullptr;
    const std::optional<int> target = componentTarget(editor);
    const IREntity::EntityId entity =
        target ? editor.entityScene_.targetEntity(*target) : IREntity::kNullEntity;
    std::vector<ComponentRecord> *records =
        target ? editor.entityScene_.targetComponents(*target) : nullptr;
    auto findRecord = [&]() -> ComponentRecord * {
        if (records == nullptr || name == nullptr)
            return nullptr;
        for (ComponentRecord &record : *records) {
            if (record.name_ == *name)
                return &record;
        }
        return nullptr;
    };
    ComponentRecord *record = findRecord();
    IRScript::LuaScript &script = editor.moduleHost_.script();

    if (IRPrefab::Widget::wasClicked(editor.componentAttachBtn_) && name != nullptr &&
        records != nullptr && record == nullptr) {
        ComponentRecord attached = makeComponentRecord(script, *name);
        if (auto error = applyComponentRecord(script, entity, attached)) {
            IR_LOG_WARN("Component not attached: {}", *error);
        } else {
            IR_LOG_INFO("component_attached name={} target={}", *name, *target);
            markDocumentEdited(editor);
            records->push_back(std::move(attached));
            record = &records->back();
        }
    }
    if (IRPrefab::Widget::wasClicked(editor.componentDetachBtn_) && record != nullptr) {
        markDocumentEdited(editor);
        detachComponentRecord(script, entity, *record);
        IR_LOG_INFO("component_detached name={} target={}", record->name_, *target);
        records->erase(records->begin() + (record - records->data()));
        record = nullptr;
    }

    std::string status = "PICK A COMPONENT";
    if (!target) {
        status = "NO TARGET (CTRL+P)";
    } else if (name != nullptr) {
        status = (*target == kEntitySceneRootTarget
                      ? std::string("ROOT")
                      : editor.entityScene_.parts()[static_cast<std::size_t>(*target)].id_) +
                 (record != nullptr ? " ATTACHED" : " NOT ATTACHED");
    }
    if (status.size() > 24)
        status = status.substr(0, 21) + "...";
    IRPrefab::Widget::setLabelText(editor.componentStatusLabel_, std::move(status));

    const std::string key =
        record != nullptr ? record->name_ + "@" + std::to_string(entity) : std::string{};
    if (key != editor.componentFieldRowsKey_) {
        destroyComponentFieldRows(editor);
        editor.componentFieldPage_ = 0;
        if (record != nullptr)
            buildComponentFieldRows(editor, *record);
        editor.componentFieldRowsKey_ = key;
    }
    for (const auto &row : editor.componentFieldRows_) {
        editor.docks_.attach("components", row.label_);
        editor.docks_.attach("components", row.input_);
    }
    if (record == nullptr)
        return;
    // Synced before a page turn: pressing the pager took the focus from a
    // text input, and its typed text commits here while its row still exists.
    syncComponentFieldRows(editor, *record, entity);
    if (editor.componentPageNextBtn_ == IREntity::kNullEntity)
        return;
    const int lastPage = componentFieldPageCount(static_cast<int>(record->fields_.size())) - 1;
    const int turned = IRMath::clamp(
        editor.componentFieldPage_ +
            (IRPrefab::Widget::wasClicked(editor.componentPageNextBtn_) ? 1 : 0) -
            (IRPrefab::Widget::wasClicked(editor.componentPagePrevBtn_) ? 1 : 0),
        0,
        lastPage
    );
    if (turned != editor.componentFieldPage_) {
        destroyComponentFieldRows(editor);
        editor.componentFieldPage_ = turned;
        buildComponentFieldRows(editor, *record);
    }
}

static std::vector<std::string> componentPaletteNames(const ModuleSessionView &view) {
    std::vector<std::string> names;
    for (const ComponentRecord &component : view.components_)
        names.push_back(component.name_);
    return names;
}

void initComponentsUi(EditorState &editor) {
    const ModuleSessionView view = editor.moduleHost_.sessionView();
    editor.componentNames_ = componentPaletteNames(view);
    if (editor.componentNames_.empty())
        return;
    const std::size_t moduleCount = editor.moduleHost_.script().luaTypedComponents().size();
    std::vector<std::string> rows;
    for (std::size_t i = 0; i < editor.componentNames_.size(); ++i)
        rows.push_back(
            i < moduleCount ? editor.componentNames_[i] : "C++ " + editor.componentNames_[i]
        );

    const auto dockBefore = editor.docks_.before();
    editor.componentsPanel_ = makeEditorPanel(
        kComponentsPanelPos,
        kComponentsPanelSize,
        "COMPONENTS",
        editor.panelTitleFont_
    );
    IREntity::setComponent(
        editor.componentsPanel_,
        IRComponents::C_HitBox2DGui{kComponentsPanelSize}
    );
    IREntity::getComponent<IRComponents::C_Widget>(editor.componentsPanel_).zOrder_ = -1;
    editor.componentList_ = IRPrefab::Widget::makeList(
        kComponentListPos,
        kComponentListSize,
        std::move(rows),
        0,
        kComponentListItemHeight
    );
    editor.componentRootToggle_ = IRPrefab::Widget::makeCheckbox(
        kComponentRootTogglePos,
        kComponentRootToggleSize,
        "ROOT",
        false
    );
    editor.componentAttachBtn_ =
        IRPrefab::Widget::makeButton(kComponentAttachPos, kComponentButtonSize, "ATTACH");
    editor.componentDetachBtn_ =
        IRPrefab::Widget::makeButton(kComponentDetachPos, kComponentButtonSize, "DETACH");
    editor.componentStatusLabel_ =
        IRPrefab::Widget::makeLabel(kComponentStatusPos, "", {}, IRRender::TextSize::SMALL);
    editor.helpEntries_.push_back(
        {editor.componentsPanel_, "COMPONENTS: attach to the selected part, or the root with ROOT."}
    );
    editor.helpEntries_.push_back(
        {editor.componentList_, "COMPONENT: module components first, then C++ ones with a factory."}
    );
    editor.helpEntries_.push_back(
        {editor.componentAttachBtn_, "ATTACH: add the component; its fields appear below."}
    );
    editor.helpEntries_.push_back({editor.componentDetachBtn_, "DETACH: remove the component."});
    editor.helpEntries_.push_back(
        {editor.componentRootToggle_, "ROOT: target the entity root instead of the selected part."}
    );
    editor.docks_.collect("components", editor.componentsPanel_, DockSide::RIGHT, dockBefore);
}

bool initModuleUi(EditorState &editor) {
    if (!editor.moduleHost_.loaded())
        return true;
    auto dockBefore = editor.docks_.before();
    editor.recipesPanel_ =
        makeEditorPanel(kRecipesPanelPos, kRecipesPanelSize, "RECIPES", editor.panelTitleFont_);
    IREntity::setComponent(editor.recipesPanel_, IRComponents::C_HitBox2DGui{kRecipesPanelSize});
    IREntity::getComponent<IRComponents::C_Widget>(editor.recipesPanel_).zOrder_ = -1;
    std::vector<std::string> names;
    const int labelWidth = kRecipeListSize.x - IRPrefab::Widget::defaultTheme().padding_ * 4;
    const auto labelText = widgetTextNow(IRRender::TextSize::SMALL);
    for (const ModuleRecipe &recipe : editor.moduleHost_.recipes()) {
        names.push_back(clipToWidth(recipe.name_, labelWidth, labelText));
    }
    const int initialRecipe = names.empty() ? -1 : 0;
    editor.recipeList_ = IRPrefab::Widget::makeList(
        kRecipeListPos,
        kRecipeListSize,
        std::move(names),
        initialRecipe,
        kRecipeListItemHeight,
        IRRender::TextSize::SMALL
    );
    for (int i = 0; i < kRecipeParamRowsPerPage; ++i) {
        const SliderGeometry geom = recipeParamSliderGeometry(i);
        editor.recipeSliders_[i] = IRPrefab::Widget::makeSlider(
            geom.pos_,
            geom.size_,
            "",
            0.0f,
            1.0f,
            0.0f,
            IRRender::TextSize::SMALL
        );
    }
    editor.recipeApplyBtn_ =
        IRPrefab::Widget::makeButton(kRecipeApplyPos, kRecipeApplySize, "APPLY");
    configureRecipeSliders(editor, initialRecipe);
    editor.helpEntries_.push_back(
        {editor.recipesPanel_, "RECIPES: pick a module recipe, set its params, APPLY."}
    );
    editor.helpEntries_.push_back(
        {editor.recipeList_, "RECIPE: choose the module recipe to apply."}
    );
    editor.helpEntries_.push_back(
        {editor.recipeApplyBtn_, "APPLY: write the recipe's cells into the set (Ctrl+Z undoes)."}
    );

    editor.docks_.collect("recipes", editor.recipesPanel_, DockSide::LEFT, dockBefore);
    const std::vector<std::string> &panelNames = editor.moduleHost_.panelNames();
    for (std::size_t i = 0; i < panelNames.size(); ++i) {
        dockBefore = editor.docks_.before();
        const ivec2 pos = modulePanelPos(static_cast<int>(i));
        const IREntity::EntityId panel =
            makeEditorPanel(pos, kModulePanelSize, panelNames[i], editor.panelTitleFont_);
        IREntity::setComponent(panel, IRComponents::C_HitBox2DGui{kModulePanelSize});
        IREntity::getComponent<IRComponents::C_Widget>(panel).zOrder_ = -1;
        editor.dockedModulePanels_.push_back(DockedModulePanel{panel, pos});
        std::string error;
        if (!editor.moduleHost_.buildPanel(i, pos, kModulePanelSize, error)) {
            IR_LOG_ERROR("Module panel build failed: {}", error);
            return false;
        }
        editor.docks_.collect("module:" + panelNames[i], panel, DockSide::LEFT, dockBefore);
    }
    return true;
}

} // namespace IRVoxelEditor
