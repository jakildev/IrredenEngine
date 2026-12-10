// Shared body of f_framebuffer_to_screen.
// Copies colour only. Carrying the framebuffer's depth into gl_FragDepth would fail the
// screen's depth test on every pixel left at the cleared far depth, dropping overlays
// composited without a depth write (secondary viewports, debug lines over empty background).
void main() {
    FragColor = texture(screenTexture, TexCoords);
}
