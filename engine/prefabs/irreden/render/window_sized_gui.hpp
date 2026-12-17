#ifndef IRREDEN_WINDOW_SIZED_GUI_H
#define IRREDEN_WINDOW_SIZED_GUI_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>

#include <irreden/common/components/component_size_triangles.hpp>
#include <irreden/render/components/component_canvas_draw_layer.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>

namespace IRPrefab::WindowSizedGui {

inline void resizeCanvasDrawLayers(IRMath::ivec2 framebufferSize) {
    const IRMath::ivec2 layerSize = IRMath::gameResolutionToSize2DIso(framebufferSize);
    IREntity::forEachComponent<IRComponents::C_CanvasDrawLayer>(
        [layerSize](IREntity::EntityId &entity, IRComponents::C_CanvasDrawLayer &) {
            auto &dimensions = IREntity::getComponent<IRComponents::C_SizeTriangles>(entity).size_;
            if (dimensions == layerSize) {
                return;
            }
            auto &textures = IREntity::getComponent<IRComponents::C_TriangleCanvasTextures>(entity);
            textures.onDestroy();
            textures = IRComponents::C_TriangleCanvasTextures{layerSize};
            textures.renderedSampleLayout_ = IRRender::TrixelSampleLayout::LOCAL_TRIANGLES;
            dimensions = layerSize;
        }
    );
}

} // namespace IRPrefab::WindowSizedGui

#endif /* IRREDEN_WINDOW_SIZED_GUI_H */
