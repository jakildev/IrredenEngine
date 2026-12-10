/*
 * Project: Irreden Engine
 * File: f_framebuffer_to_screen.glsl
 * Author: Evin Killian jakildev@gmail.com
 * Created Date: October 2023
 * -----
 * Modified By: <your_name> <Month> <YYYY>
 */

#version 450 core
out vec4 FragColor;

in vec2 TexCoords;

layout (binding = 0) uniform sampler2D screenTexture;

#include "f_framebuffer_to_screen_body.glsl"
