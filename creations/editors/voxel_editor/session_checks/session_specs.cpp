#include "session_checks.hpp"

#include <filesystem>
#include <variant>

namespace IRVoxelEditor {

namespace {

// Runs <module dir>/session_expect.lua and returns the table it yields, with
// its path in @p path. Without a module, or on a sidecar that does not yield
// a table, appends the reason to @p errors and returns nullopt.
std::optional<sol::table> loadSessionExpect(
    EditorState &editor,
    const std::string &session,
    std::string &path,
    std::vector<std::string> &errors
) {
    if (!editor.moduleHost_.loaded()) {
        errors.push_back(session + " needs --module <dir>");
        return std::nullopt;
    }
    path = (std::filesystem::path(editor.moduleHost_.dir()) / "session_expect.lua").string();
    sol::state &lua = editor.moduleHost_.script().lua();
    sol::protected_function_result result = lua.safe_script_file(path, sol::script_pass_on_error);
    if (!result.valid()) {
        const sol::error err = result;
        errors.push_back(path + ": " + err.what());
        return std::nullopt;
    }
    const sol::object returned = result;
    if (returned.get_type() != sol::type::table) {
        errors.push_back(path + ": must return a table");
        return std::nullopt;
    }
    return returned.as<sol::table>();
}

// Resolves the sidecar's `<key> = { name, values }` against the loaded module
// for a voxel set of @p size: the recipe's list row and slider drags, and its
// cells at those values and at its defaults. Returns the problem, or nullopt.
std::optional<std::string> resolveRecipeExpect(
    EditorState &editor,
    const sol::optional<sol::table> &recipeExpect,
    const std::string &key,
    ivec3 size,
    Session::ModuleSessionSpec &spec
) {
    const sol::optional<std::string> recipeName =
        recipeExpect ? (*recipeExpect)["name"] : sol::optional<std::string>{};
    if (!recipeName)
        return "needs " + key + " = { name, values }";
    const std::vector<ModuleRecipe> &recipes = editor.moduleHost_.recipes();
    const auto recipeIt = std::find_if(recipes.begin(), recipes.end(), [&](const ModuleRecipe &r) {
        return r.name_ == *recipeName;
    });
    if (recipeIt == recipes.end())
        return "recipe '" + *recipeName + "' is not registered by the module";
    const std::size_t recipeIndex = static_cast<std::size_t>(recipeIt - recipes.begin());
    spec.recipe_ = *recipeName;

    const sol::optional<sol::table> values = (*recipeExpect)["values"];
    std::vector<float> sessionValues;
    std::vector<float> defaultValues;
    for (std::size_t i = 0; i < recipeIt->params_.size(); ++i) {
        const RecipeParam &param = recipeIt->params_[i];
        defaultValues.push_back(param.default_);
        const sol::optional<float> value = values ? (*values)[param.name_] : sol::optional<float>{};
        if (!value) {
            sessionValues.push_back(param.default_);
            continue;
        }
        if (*value < param.min_ || *value > param.max_)
            return "value for param '" + param.name_ + "' is outside its range";
        if (*value == param.default_)
            return "value for param '" + param.name_ + "' equals its default";
        spec.values_.push_back({param.name_, *value});
        sessionValues.push_back(*value);
    }
    if (spec.values_.empty())
        return key + ".values must move at least one param off its default";

    std::vector<RecipeCell> applied;
    std::vector<RecipeCell> atDefaults;
    std::string error;
    if (!editor.moduleHost_.evaluate(recipeIndex, sessionValues, size, {}, applied, error) ||
        !editor.moduleHost_.evaluate(recipeIndex, defaultValues, size, {}, atDefaults, error))
        return error;
    for (const RecipeCell &cell : applied)
        spec.appliedCells_.push_back(cell.local_);
    for (const RecipeCell &cell : atDefaults) {
        if (std::find(spec.appliedCells_.begin(), spec.appliedCells_.end(), cell.local_) ==
            spec.appliedCells_.end())
            spec.defaultOnlyCells_.push_back(cell.local_);
    }
    if (spec.appliedCells_.empty())
        return "recipe '" + *recipeName + "' writes no cells at the session's values";
    return std::nullopt;
}

} // namespace

// Resolves a component session from <module dir>/session_expect.lua's
// `<key> = { component, field, value, default }` against the loaded module and
// the COMPONENTS panel layout: `componentAttach` for component_attach,
// `componentFieldPage` for component_field_page, whose field must lie past the
// first page of the field area, and `componentFieldKey` for
// component_field_key, whose field name must not be a Lua identifier.
Session::ComponentAttachSpec resolveComponentAttachSpec(EditorState &editor, Session::Id id) {
    const bool paged = id == Session::Id::COMPONENT_FIELD_PAGE;
    const bool keyed = id == Session::Id::COMPONENT_FIELD_KEY;
    const std::string entryKey = paged   ? "componentFieldPage"
                                 : keyed ? "componentFieldKey"
                                         : "componentAttach";
    Session::ComponentAttachSpec spec;
    spec.session_ = paged                            ? "component_field_page"
                    : keyed                          ? "component_field_key"
                    : id == Session::Id::REMOVE_PART ? "remove_part"
                                                     : "component_attach";
    std::string path;
    const std::optional<sol::table> expect =
        loadSessionExpect(editor, spec.session_, path, spec.errors_);
    if (!expect)
        return spec;
    auto fail = [&spec, &path](const std::string &why) {
        spec.errors_.push_back(path + ": " + why);
        return spec;
    };
    IRScript::LuaScript &script = editor.moduleHost_.script();
    const sol::optional<sol::table> entry = (*expect)[entryKey];
    const sol::optional<std::string> component =
        entry ? (*entry)["component"] : sol::optional<std::string>{};
    const sol::optional<std::string> fieldName =
        entry ? (*entry)["field"] : sol::optional<std::string>{};
    if (!component || !fieldName)
        return fail("needs " + entryKey + " = { component, field, value, default }");
    spec.component_ = *component;
    spec.field_ = *fieldName;

    const IRScript::LuaTypedComponentInfo *info =
        IRVoxelEditor::detail::findModuleComponent(script, spec.component_);
    if (info == nullptr)
        return fail("component '" + spec.component_ + "' is not registered by the module");

    // The panel lays a record's fields out in the record's order.
    const ComponentRecord layout = makeComponentRecord(script, spec.component_);
    const auto field =
        std::find_if(layout.fields_.begin(), layout.fields_.end(), [&spec](const auto &f) {
            return f.name_ == spec.field_;
        });
    if (field == layout.fields_.end())
        return fail("component '" + spec.component_ + "' has no field '" + spec.field_ + "'");
    const int fieldIndex = static_cast<int>(field - layout.fields_.begin());
    const int fieldPage = fieldIndex / kComponentFieldRowsPerPage;
    if (paged && fieldPage == 0)
        return fail("field '" + spec.field_ + "' is on the first page of the field area");
    if (keyed && IRScript::isLuaIdentifier(spec.field_))
        return fail("field '" + spec.field_ + "' is a Lua identifier");

    spec.value_ = IRVoxelEditor::detail::fieldValueFromRow(field->type_, (*entry)["value"]);
    spec.default_ = IRVoxelEditor::detail::fieldValueFromRow(field->type_, (*entry)["default"]);
    if (std::holds_alternative<std::monostate>(spec.value_) ||
        std::holds_alternative<std::monostate>(spec.default_))
        return fail(
            "value and default must be " + std::string(IRScript::toString(field->type_)) +
            " values the panel can type"
        );
    if (spec.value_ == spec.default_)
        return fail("value equals the field's default");
    spec.typedText_ = formatFieldValue(spec.value_);
    if (parseFieldText(field->type_, spec.typedText_) != std::optional{spec.value_})
        return fail("value '" + spec.typedText_ + "' does not type back to itself");
    return spec;
}

// Resolves module_loaded's expectations from <module dir>/session_expect.lua
// against the loaded module: its components and panels, and its `recipe`.
Session::ModuleSessionSpec resolveModuleSessionSpec(EditorState &editor) {
    Session::ModuleSessionSpec spec;
    std::string path;
    const std::optional<sol::table> expect =
        loadSessionExpect(editor, "module_loaded", path, spec.errors_);
    if (!expect)
        return spec;
    auto fail = [&spec, &path](const std::string &why) {
        spec.errors_.push_back(path + ": " + why);
        return spec;
    };

    if (const sol::optional<sol::table> components = (*expect)["components"]) {
        for (std::size_t i = 1; i <= components->size(); ++i) {
            const sol::table entry = (*components)[i];
            const sol::optional<std::string> name = entry["name"];
            const sol::optional<int> fieldCount = entry["fieldCount"];
            if (!name || !fieldCount)
                return fail("each components entry needs name and fieldCount");
            spec.components_.push_back({*name, *fieldCount});
        }
    }
    if (const sol::optional<sol::table> panels = (*expect)["panels"]) {
        for (std::size_t i = 1; i <= panels->size(); ++i) {
            const sol::table entry = (*panels)[i];
            const sol::optional<std::string> name = entry["name"];
            const sol::optional<std::string> label = entry["label"];
            if (!name || !label)
                return fail("each panels entry needs name and label");
            spec.panels_.push_back({*name, *label});
        }
    }
    if (const auto error = resolveRecipeExpect(
            editor,
            (*expect)["recipe"],
            "recipe",
            editor.editableSceneSize_,
            spec
        ))
        return fail(*error);
    return spec;
}

// Resolves composite_proof from the sidecar's `compositeProof = { stem, frame }`
// (each a `{ name, values }` recipe, evaluated at the proof's part size) and
// from the COMPONENTS list, which must show the engine's C_AutoSpin.
Session::CompositeProofSpec resolveCompositeProofSpec(EditorState &editor) {
    Session::CompositeProofSpec spec;
    std::string path;
    const std::optional<sol::table> expect =
        loadSessionExpect(editor, "composite_proof", path, spec.errors_);
    if (!expect)
        return spec;
    auto fail = [&spec, &path](const std::string &why) {
        spec.errors_.push_back(path + ": " + why);
        return spec;
    };
    const sol::optional<sol::table> entry = (*expect)["compositeProof"];
    if (!entry)
        return fail("needs compositeProof = { stem, frame }");
    if (const auto error = resolveRecipeExpect(
            editor,
            (*entry)["stem"],
            "compositeProof.stem",
            Session::kCompositeProofPartSize,
            spec.stem_
        ))
        return fail(*error);
    if (const auto error = resolveRecipeExpect(
            editor,
            (*entry)["frame"],
            "compositeProof.frame",
            Session::kCompositeProofPartSize,
            spec.frame_
        ))
        return fail(*error);

    return spec;
}

} // namespace IRVoxelEditor
