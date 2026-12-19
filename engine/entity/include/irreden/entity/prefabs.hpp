#ifndef PREFABS_H
#define PREFABS_H

namespace IREntity {

enum PrefabTypes {
    kExample,
    kMidiDevice,
    kMouseScroll,
    kVoxelPoolCanvas,
    kTrixelCanvas,
    kFramebuffer
};

template <PrefabTypes type> struct Prefab;
} // namespace IREntity

#endif /* PREFABS_H */
