// Shared body of v_framebuffer_to_screen.
void main() {
    ivec2 screenSize = textureSize(screenTexture, 0);
    TexCoords = aTexCoords + (textureOffset / vec2(screenSize));
    gl_Position = model * vec4(aPos, 1.0f, 1.0f);
}
