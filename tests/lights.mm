#import <AppKit/AppKit.h>
#include <QWidget>

bool checkLights(QWidget *widget, bool visible) {
    NSWindow *window = [(__bridge NSView *)(void *)widget->winId() window];
    if (!(window.styleMask & NSWindowStyleMaskTitled) || !(window.styleMask & NSWindowStyleMaskResizable))
        return false;
    for (auto kind : {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton}) {
        auto button = [window standardWindowButton:kind];
        if (!button || button.hidden == visible) return false;
    }
    return true;
}
