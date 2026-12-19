#include <irreden/render/metal/metal_cocoa_bridge.hpp>

#define GLFW_EXPOSE_NATIVE_COCOA
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#import <Cocoa/Cocoa.h>
#import <dispatch/dispatch.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <QuartzCore/CATransaction.h>

#include <cstring>

namespace IRRender {

namespace {

// The layer can display the loading image before the renderer has a device.
// Keep the same tree when Metal attaches so configuring it never uncovers an
// empty window between startup milestones.
CAMetalLayer *windowLayer(NSWindow *window) {
    NSView *view = window.contentView;
    if ([view.layer isKindOfClass:[CAMetalLayer class]]) {
        return (CAMetalLayer *)view.layer;
    }
    CAMetalLayer *layer = [CAMetalLayer layer];
    layer.frame = view.bounds;
    layer.contentsScale = window.backingScaleFactor;
    view.layer = layer;
    view.wantsLayer = YES;
    return layer;
}

CALayer *loadingOverlay(CAMetalLayer *layer) {
    for (CALayer *child in layer.sublayers) {
        if ([child.name isEqualToString:@"IrredenStartup"]) {
            return child;
        }
    }
    return nil;
}

} // namespace

void showMetalLoadingScreen(
    void *glfwWindow,
    const unsigned char *pixels,
    int width,
    int height,
    int displayWidth,
    int displayHeight
) {
    @autoreleasepool {
        NSWindow *window = glfwGetCocoaWindow(static_cast<GLFWwindow *>(glfwWindow));
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        CAMetalLayer *layer = windowLayer(window);
        CALayer *overlay = loadingOverlay(layer);
        if (!overlay) {
            overlay = [CALayer layer];
            overlay.name = @"IrredenStartup";
            overlay.autoresizingMask = kCALayerWidthSizable | kCALayerHeightSizable;
            overlay.backgroundColor = [NSColor colorWithDeviceRed:pixels[0] / 255.0
                                                            green:pixels[1] / 255.0
                                                             blue:pixels[2] / 255.0
                                                            alpha:1.0].CGColor;
            [layer addSublayer:overlay];
            CALayer *image = [CALayer layer];
            image.magnificationFilter = kCAFilterNearest;
            [overlay addSublayer:image];
        }
        overlay.frame = layer.bounds;
        CALayer *image = overlay.sublayers.firstObject;
        const CGFloat scale = window.backingScaleFactor;
        const CGFloat w = displayWidth / scale;
        const CGFloat h = displayHeight / scale;
        image.frame = CGRectMake((overlay.bounds.size.width - w) / 2,
                                 (overlay.bounds.size.height - h) / 2, w, h);
        NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc]
            initWithBitmapDataPlanes:nullptr
                          pixelsWide:width
                          pixelsHigh:height
                       bitsPerSample:8
                     samplesPerPixel:4
                            hasAlpha:YES
                            isPlanar:NO
                      colorSpaceName:NSDeviceRGBColorSpace
                         bytesPerRow:width * 4
                        bitsPerPixel:32];
        if (bitmap) {
            std::memcpy(bitmap.bitmapData, pixels, width * height * 4);
            image.contents = (__bridge id)bitmap.CGImage;
#if !__has_feature(objc_arc)
            [bitmap release];
#endif
        }
        [CATransaction commit];
        // Shader compilation runs on the main thread between updates.
        [CATransaction flush];
    }
}

bool dismissMetalLoadingScreenOnPresent(void *drawablePtr) {
    id<CAMetalDrawable> drawable = (__bridge id<CAMetalDrawable>)drawablePtr;
    CALayer *overlay = loadingOverlay(drawable.layer);
    if (!overlay) {
        return false;
    }
    // A submitted command buffer can still be waiting on the display.
    // Capture just the overlay, which can outlive the startup source cache.
    [drawable addPresentedHandler:^(id<MTLDrawable> presented) {
        // A discarded drawable reports zero; removing the image then would
        // uncover a layer with no frame on it yet.
        if (presented.presentedTime <= 0.0) {
            return;
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            [CATransaction begin];
            [CATransaction setDisableActions:YES];
            [overlay removeFromSuperlayer];
            [CATransaction commit];
        });
    }];
    return true;
}

void *createMetalLayerForWindow(void *glfwWindow, void *mtlDevice) {
    NSWindow *nsWindow = glfwGetCocoaWindow(static_cast<GLFWwindow *>(glfwWindow));
    NSView *contentView = [nsWindow contentView];
    CAMetalLayer *metalLayer = windowLayer(nsWindow);
    metalLayer.device = (__bridge id<MTLDevice>)mtlDevice;
    metalLayer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    metalLayer.framebufferOnly = NO;

    CGSize viewSize = [contentView bounds].size;
    CGFloat scaleFactor = [nsWindow backingScaleFactor];
    metalLayer.contentsScale = scaleFactor;
    metalLayer.drawableSize = CGSizeMake(viewSize.width * scaleFactor,
                                         viewSize.height * scaleFactor);

    return (__bridge void *)metalLayer;
}

void resizeMetalLayer(void *layerPtr, int widthPixels, int heightPixels) {
    CAMetalLayer *layer = (__bridge CAMetalLayer *)layerPtr;
    layer.drawableSize = CGSizeMake(widthPixels, heightPixels);
}

} // namespace IRRender
