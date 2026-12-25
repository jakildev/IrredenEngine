#ifndef SHAPE_DEBUG_ARGS_H
#define SHAPE_DEBUG_ARGS_H

#include "shape_debug_state.hpp"

namespace IRShapeDebug {

void registerCliArgs(ShapeDebugState &state);
bool readCliArgs(ShapeDebugState &state);
void registerDemoSettings(ShapeDebugState &state);
const char *pivotVerifyBlockName(PivotVerifyBlock block);

} // namespace IRShapeDebug

#endif // SHAPE_DEBUG_ARGS_H
