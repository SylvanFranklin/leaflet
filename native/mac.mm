#import <AppKit/AppKit.h>
#import <CoreServices/CoreServices.h>
#include "library.h"

void trafficLights(QWidget *widget, bool visible) {
    NSWindow *window = [(__bridge NSView *)(void *)widget->winId() window];
    const bool dark = widget->palette().window().color() == Qt::black;
    window.appearance = [NSAppearance appearanceNamed:dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
    window.titleVisibility = NSWindowTitleHidden;
    window.titlebarAppearsTransparent = YES;
    if (@available(macOS 11.0, *)) window.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
    if (!(window.styleMask & NSWindowStyleMaskFullSizeContentView))
        window.styleMask |= NSWindowStyleMaskFullSizeContentView;
    window.backgroundColor = dark ? NSColor.blackColor : NSColor.windowBackgroundColor;
    for (auto button : {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton})
        [window standardWindowButton:button].hidden = !visible;
}

QString appleDefinition(QString word) {
    @autoreleasepool {
        auto text = word.toNSString();
        auto result = DCSCopyTextDefinition(nullptr, (__bridge CFStringRef)text, CFRangeMake(0, text.length));
        return result ? QString::fromNSString(CFBridgingRelease(result)) : QString();
    }
}

QVector<Book> appleScan(const Settings &s) {
    QVector<Book> result;
    @autoreleasepool {
        auto keys = @[ NSURLContentModificationDateKey, NSURLIsRegularFileKey, NSURLFileSizeKey ];
        auto options = NSDirectoryEnumerationSkipsHiddenFiles | NSDirectoryEnumerationSkipsPackageDescendants;
        for (const auto &root : s.roots) {
            if (excludedRoot(root)) continue;
            auto walk =
                [NSFileManager.defaultManager enumeratorAtURL:[NSURL fileURLWithPath:root.toNSString()]
                                   includingPropertiesForKeys:keys
                                                      options:options
                                                 errorHandler:nil];
            for (NSURL *file in walk)
                @autoreleasepool {
                    auto name = QString::fromNSString(file.lastPathComponent);
                    if (s.skip.contains(name)) {
                        [walk skipDescendants];
                        continue;
                    }
                    if (!name.endsWith(".pdf", Qt::CaseInsensitive) || name.size() == 4) continue;
                    NSDictionary *values = [file resourceValuesForKeys:keys error:nil];
                    if (![values[NSURLIsRegularFileKey] boolValue]) continue;
                    result.append({name.chopped(4), QString::fromNSString(file.path),
                                   [values[NSURLContentModificationDateKey] timeIntervalSince1970],
                                   [values[NSURLFileSizeKey] longLongValue]});
                }
        }
    }
    return result;
}

// Read only the original download URL, never the referring page.
#include <sys/xattr.h>
QString downloadSource(const QString &path) {
    @autoreleasepool {
        char bytes[16384];
        auto n = getxattr(QFile::encodeName(path).constData(), "com.apple.metadata:kMDItemWhereFroms", bytes,
                          sizeof(bytes), 0, 0);
        if (n <= 0) return {};
        NSData *data = [NSData dataWithBytes:bytes length:n];
        id values = [NSPropertyListSerialization propertyListWithData:data options:NSPropertyListImmutable
                                                               format:nil error:nil];
        if (![values isKindOfClass:NSArray.class]) return {};
        id source = [(NSArray *)values firstObject];
        return [source isKindOfClass:NSString.class] ? QString::fromNSString(source) : QString();
    }
}
