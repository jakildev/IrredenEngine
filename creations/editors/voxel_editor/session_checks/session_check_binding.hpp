#ifndef EDITOR_SESSION_CHECK_BINDING_H
#define EDITOR_SESSION_CHECK_BINDING_H

namespace IRVoxelEditor {

struct EditorState;

// The context every session predicate receives: the caller-owned editor beside
// the check its assertion was built with. A recipe is built without an editor,
// so bindSessionChecks() wraps each predicate's context before replay; a
// predicate reads both through boundCheck() and never casts the context itself.
struct SessionCheckBinding {
    EditorState &editor_;
    const void *check_;
};

template <typename Check> struct BoundCheck {
    EditorState &editor_;
    const Check &check_;
};

template <typename Check> BoundCheck<Check> boundCheck(const void *context) {
    const auto &binding = *static_cast<const SessionCheckBinding *>(context);
    return {binding.editor_, *static_cast<const Check *>(binding.check_)};
}

inline EditorState &boundEditor(const void *context) {
    return static_cast<const SessionCheckBinding *>(context)->editor_;
}

} // namespace IRVoxelEditor

#endif // EDITOR_SESSION_CHECK_BINDING_H
