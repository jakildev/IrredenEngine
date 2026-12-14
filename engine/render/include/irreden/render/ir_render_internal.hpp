#ifndef IR_RENDER_INTERNAL_H
#define IR_RENDER_INTERNAL_H

// Render internals that are not creation API: shader file paths, the shader
// and vertex-layout wrappers, 2D quad geometry and image I/O. Include this (or
// the specific header) where those symbols are used; ir_render.hpp does not
// export them once IR_RENDER_STRICT_UMBRELLA is defined.

#include <irreden/render/image_data.hpp>
#include <irreden/render/shader.hpp>
#include <irreden/render/shader_names.hpp>
#include <irreden/render/shapes_2d.hpp>
#include <irreden/render/vao.hpp>

#endif /* IR_RENDER_INTERNAL_H */
