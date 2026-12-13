#ifndef COMPONENT_FRAME_DATA_TRIXEL_TO_FRAMEBUFFER_H
#define COMPONENT_FRAME_DATA_TRIXEL_TO_FRAMEBUFFER_H

#include <irreden/ir_render.hpp>

namespace IRComponents {

struct C_FrameDataTrixelToFramebuffer {
    IRRender::FrameDataTrixelToFramebuffer frameData_;

    C_FrameDataTrixelToFramebuffer()
        : frameData_{} {}

    void updateFrameData(const IRRender::Buffer *frameDataBuffer) const {
        frameDataBuffer->subData(0, sizeof(IRRender::FrameDataTrixelToFramebuffer), &frameData_);
    }
};

} // namespace IRComponents

#endif /* COMPONENT_FRAME_DATA_TRIXEL_TO_FRAMEBUFFER_H */
