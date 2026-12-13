#ifndef ENTITY_FRAMEBUFFER_H
#define ENTITY_FRAMEBUFFER_H

#include <irreden/common/components/component_name.hpp>
#include <irreden/render/components/component_trixel_framebuffer.hpp>
#include <irreden/render/components/component_zoom_level.hpp>
#include <irreden/render/components/component_frame_data_trixel_to_framebuffer.hpp>

namespace IREntity {

template <> struct Prefab<PrefabTypes::kFramebuffer> {
    static EntityId create(
        std::string framebufferName,
        IRMath::ivec2 framebufferSize,
        IRMath::ivec2 framebufferExtraPixelBufferSize,
        float startZoomLevel = 1.0f
    ) {
        // C_LocalTransform / C_WorldTransform auto-attach in createEntity;
        // FRAMEBUFFER_TO_SCREEN reads C_WorldTransform.translation_ for the
        // camera-offset math (default identity translation == vec3(0)).
        EntityId framebufer = createEntity(
            IRComponents::C_Name{framebufferName},
            IRComponents::C_TrixelCanvasFramebuffer{
                framebufferSize,
                framebufferExtraPixelBufferSize
            },
            IRComponents::C_FrameDataTrixelToFramebuffer{},
            IRComponents::C_ZoomLevel{startZoomLevel}
        );

        setName(framebufer, framebufferName);
        return framebufer;
    }
};
} // namespace IREntity

#endif /* ENTITY_FRAMEBUFFER_H */
