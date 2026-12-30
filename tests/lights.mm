#import <AppKit/AppKit.h>
#include <QWidget>

bool checkLights(QWidget *widget, bool visible) {
    NSWindow *window = [(__bridge NSView *)(void *)widget->winId() window];
    if (![window.appearance.name isEqualToString:NSAppearanceNameDarkAqua] ||
        ![window.backgroundColor isEqual:NSColor.blackColor])
        return false;
    if (!(window.styleMask & NSWindowStyleMaskTitled) || !(window.styleMask & NSWindowStyleMaskResizable))
        return false;
    if (window.titleVisibility != NSWindowTitleHidden || !window.titlebarAppearsTransparent ||
        !(window.styleMask & NSWindowStyleMaskFullSizeContentView))
        return false;
    if (NSHeight(window.contentView.frame) != NSHeight(window.frame)) return false;
    for (auto kind : {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton}) {
        auto button = [window standardWindowButton:kind];
        if (!button || button.hidden == visible) return false;
    }
    return true;
}
