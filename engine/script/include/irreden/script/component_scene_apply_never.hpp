#ifndef COMPONENT_SCENE_APPLY_NEVER_H
#define COMPONENT_SCENE_APPLY_NEVER_H

namespace IRComponents {

// No entity carries this private tag. SCENE_APPLY therefore runs beginTick
// once per INPUT pass without iterating gameplay rows.
struct C_SceneApplyNever {};

} // namespace IRComponents

#endif /* COMPONENT_SCENE_APPLY_NEVER_H */
