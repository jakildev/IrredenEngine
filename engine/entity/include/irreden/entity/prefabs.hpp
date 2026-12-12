#ifndef PREFABS_H
#define PREFABS_H

namespace IREntity {

enum PrefabTypes {
    kExample,
    kVoxelSprite,
    kSingleVoxel,
    kMidiDevice,
    kMidiMessageOut,
    kVoxelParticle,
    kMidiSequenceAnimated,
    kKeyMouseButton,
    kMouseScroll,
    kVoxelPoolCanvas,
    kTrixelCanvas,
    kFramebuffer
};

template <PrefabTypes type> struct Prefab;
} // namespace IREntity

#endif /* PREFABS_H */
