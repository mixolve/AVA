// JUCE OpenGL must be included before AppKit imports native GL types.
// Do not inject the JUCE namespace into Apple SDK headers: Carbon declares
// its own Point and Component types. Keep this setting local to this TU.
#ifndef DONT_SET_USING_JUCE_NAMESPACE
 #define DONT_SET_USING_JUCE_NAMESPACE 1
#endif
#include "WindowGeometry.h"
#include "DragCursor.h"

#import <AppKit/AppKit.h>

namespace window_geometry
{
namespace
{
NSWindow* getWindow(juce::Component& component)
{
    auto* view = static_cast<NSView*>(component.getWindowHandle());
    return view != nil ? [view window] : nil;
}

CGFloat desktopTop()
{
    return NSMaxY([[[NSScreen screens] firstObject] frame]);
}
}

bool canMoveNativeWindow(juce::Component& component)
{
    auto* window = getWindow(component);
    if (window == nil || (window.styleMask & NSWindowStyleMaskFullScreen) != 0) return false;
    if (dynamic_cast<juce::AudioProcessorEditor*>(&component) == nullptr) return true;
    const auto editor = component.getScreenBounds();
    const auto content = window.contentView.bounds;
    return editor.getWidth() >= content.size.width * 0.65
        && editor.getHeight() >= content.size.height * 0.65;
}

juce::Rectangle<int> getBounds(juce::Component& component)
{
    if (auto* window = getWindow(component))
    {
        const auto frame = [window frame];
        return { juce::roundToInt(frame.origin.x), juce::roundToInt(desktopTop() - NSMaxY(frame)),
                 juce::roundToInt(frame.size.width), juce::roundToInt(frame.size.height) };
    }
    return component.getTopLevelComponent()->getScreenBounds();
}

void setPosition(juce::Component& component, juce::Point<int> position)
{
    if (auto* window = getWindow(component))
        [window setFrameTopLeftPoint:NSMakePoint(position.x, desktopTop() - position.y)];
}

std::vector<SnapTarget> getScreenSnapTargets()
{
    std::vector<SnapTarget> targets;
    for (NSScreen* screen in [NSScreen screens])
    {
        const auto frame = screen.visibleFrame;
        targets.push_back({ { juce::roundToInt(frame.origin.x),
            juce::roundToInt(desktopTop() - NSMaxY(frame)),
            juce::roundToInt(frame.size.width), juce::roundToInt(frame.size.height) }, true });
    }
    return targets;
}

void syncAuxiliaryWindow(juce::Component& component, juce::Component* owner,
                         bool pinned, bool raise)
{
    auto* window = getWindow(component);
    auto* hostWindow = owner != nullptr ? getWindow(*owner) : nil;
    if (window == nil || window == hostWindow) return;

    const NSInteger hostLevel = hostWindow != nil ? hostWindow.level : NSNormalWindowLevel;
    const NSInteger floatingLevel = NSFloatingWindowLevel;
    const NSInteger aboveHostLevel = hostLevel + 1;
    const NSInteger pinnedLevel = aboveHostLevel > floatingLevel ? aboveHostLevel : floatingLevel;
    const NSInteger level = pinned ? pinnedLevel
                                  : (NSApp.active ? hostLevel : NSNormalWindowLevel);
    // No native child relationship: either window can be frontmost when unpinned.
    if (window.level != level) window.level = level;
    if (window.hidesOnDeactivate) window.hidesOnDeactivate = NO;
    if (raise && window.visible) [window orderFront:nil];
}

void returnAuxiliaryKeyboardFocus(juce::Component& component, juce::Component& owner,
                                  bool pinned)
{
    auto* window = getWindow(component);
    auto* hostWindow = getWindow(owner);
    auto* hostView = static_cast<NSView*>(owner.getWindowHandle());
    if (window == nil || hostWindow == nil || hostWindow == window || hostView == nil
        || !window.isKeyWindow || !hostWindow.canBecomeKeyWindow) return;
    // makeKeyWindow (not makeKeyAndOrderFront) leaves the independent ANA
    // window above the editor. The host receives its real native key events.
    [hostWindow makeKeyWindow];
    if (hostWindow.isKeyWindow)
    {
        [hostWindow makeFirstResponder:hostView];
        syncAuxiliaryWindow(component, &owner, pinned, false);
    }
}

void returnAuxiliaryKeyboardFocusToHost(juce::Component& component, void* hostHandle, bool pinned)
{
    auto* window = getWindow(component);
    if (window == nil || !window.isKeyWindow || hostHandle == nullptr) return;
    id native = static_cast<id>(hostHandle);
    NSWindow* host = nil;
    if ([native isKindOfClass:[NSView class]]) host = [(NSView*) native window];
    else if ([native isKindOfClass:[NSWindow class]]) host = (NSWindow*) native;
    if (host == nil || host == window || !host.isVisible || !host.canBecomeKeyWindow) return;
    [host makeKeyWindow];
    if (host.isKeyWindow) syncAuxiliaryWindow(component, nullptr, pinned, false);
}

}

namespace drag_cursor_detail
{
void hideSystemCursor()
{
    [NSCursor hide];
}

void showSystemCursor()
{
    [NSCursor unhide];
}
}

//==============================================================================
// NST: consume promised files from REAPER's "render item to new file" drag.
// JUCE 9's FileDragAndDropTarget handles existing file URLs, but its macOS
// native peer does not request NSFilePromiseReceiver/legacy promised files.
// Adapt only this JUCE peer instance; never swizzle the shared JUCE class.
#include "MacFilePromiseDrop.h"
#import <objc/runtime.h>
#import <CoreServices/CoreServices.h>
#include <algorithm>
#include <functional>
#include <vector>

struct AVANSTDropHandler
{
    juce::Component::SafePointer<juce::Component> target;
    std::function<void(const juce::File&, const juce::String&)> onFile;
};

@interface AVANSTFilePromiseContext : NSObject
{
@public
    std::vector<AVANSTDropHandler> handlers;
    NSOperationQueue* queue;
}
@end

@implementation AVANSTFilePromiseContext
- (instancetype)init
{
    self = [super init];
    if (self != nil)
    {
        queue = [[NSOperationQueue alloc] init];
        [queue setMaxConcurrentOperationCount:1];
        [queue setName:@"AVA NST promised audio file import"];
    }
    return self;
}
- (void)dealloc
{
    [queue cancelAllOperations];
    [queue release];
    [super dealloc];
}
@end

namespace
{
static char nstPromiseContextKey;

AVANSTFilePromiseContext* getNstPromiseContext(id view)
{
    return (AVANSTFilePromiseContext*) objc_getAssociatedObject(view, &nstPromiseContextKey);
}

bool isNstPromise(NSPasteboard* pasteboard)
{
    for (NSString* type in [NSFilePromiseReceiver readableDraggedTypes])
        if ([[pasteboard types] containsObject:type]) return true;

    JUCE_BEGIN_IGNORE_DEPRECATION_WARNINGS
    return [[pasteboard types] containsObject:NSFilesPromisePboardType]
        || [[pasteboard types] containsObject:(NSString*) kPasteboardTypeFileURLPromise];
    JUCE_END_IGNORE_DEPRECATION_WARNINGS
}

bool isInsideNstDrop(id view, id<NSDraggingInfo> sender,
                     const AVANSTDropHandler& handler)
{
    if (handler.target == nullptr) return false;
    auto* panel = handler.target.getComponent();
    if (panel == nullptr || !panel->isShowing()) return false;
    auto* root = panel->getTopLevelComponent();
    if (root == nullptr || root->getWindowHandle() != view) return false;

    const NSPoint point = [(NSView*) view convertPoint:[sender draggingLocation] fromView:nil];
    const auto panelPoint = panel->getLocalPoint(root,
        juce::Point<float>((float) point.x, (float) point.y));
    return panel->getLocalBounds().toFloat().contains(panelPoint);
}

template <typename Return>
Return nstForwardNativeDrag(id view, SEL selector, id<NSDraggingInfo> sender)
{
    const Class parentClass = class_getSuperclass(object_getClass(view));
    const IMP original = class_getMethodImplementation(parentClass, selector);
    return reinterpret_cast<Return (*)(id, SEL, id<NSDraggingInfo>)>(original)(view, selector, sender);
}

const AVANSTDropHandler* findNstPromiseTarget(id view, id<NSDraggingInfo> sender)
{
    if (!isNstPromise([sender draggingPasteboard])) return nullptr;
    if (auto* context = getNstPromiseContext(view))
        for (const auto& handler : context->handlers)
            if (isInsideNstDrop(view, sender, handler)) return &handler;
    return nullptr;
}

bool shouldAcceptNstPromise(id view, id<NSDraggingInfo> sender)
{
    return findNstPromiseTarget(view, sender) != nullptr;
}

NSDragOperation nstPromiseDragEntered(id view, SEL selector, id<NSDraggingInfo> sender)
{
    if (shouldAcceptNstPromise(view, sender)) return NSDragOperationCopy;
    return nstForwardNativeDrag<NSDragOperation>(view, selector, sender);
}

BOOL nstPromisePrepare(id view, SEL selector, id<NSDraggingInfo> sender)
{
    if (shouldAcceptNstPromise(view, sender)) return YES;
    return nstForwardNativeDrag<BOOL>(view, selector, sender);
}

void notifyNstPromise(const AVANSTDropHandler& handler,
                      const juce::File& file, const juce::String& error)
{
    const auto safe = handler.target;
    const auto onFile = handler.onFile;
    juce::MessageManager::callAsync([safe, onFile, file, error]
    {
        if (safe != nullptr && onFile) onFile(file, error);
    });
}

BOOL nstPromisePerform(id view, SEL selector, id<NSDraggingInfo> sender)
{
    const auto* selectedHandler = findNstPromiseTarget(view, sender);
    if (selectedHandler == nullptr)
        return nstForwardNativeDrag<BOOL>(view, selector, sender);

    // Copy the handler so that asynchronous file delivery never dereferences
    // an Objective-C context after the editor or its native view closes.
    const auto handler = *selectedHandler;
    auto* context = getNstPromiseContext(view);
    const auto destination = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("ava-nst-promise-" + juce::Uuid().toString());
    if (destination.createDirectory().failed())
    {
        notifyNstPromise(handler, {}, "Cannot create temporary destination");
        return NO;
    }

    NSString* destinationPath = [NSString stringWithUTF8String:destination.getFullPathName().toRawUTF8()];
    if (destinationPath == nil)
    {
        notifyNstPromise(handler, {}, "Cannot encode temporary destination path");
        destination.deleteRecursively();
        return NO;
    }
    NSURL* destinationURL = [NSURL fileURLWithPath:destinationPath isDirectory:YES];
    NSPasteboard* pasteboard = [sender draggingPasteboard];
    NSArray<NSFilePromiseReceiver*>* receivers =
        [pasteboard readObjectsForClasses:@[[NSFilePromiseReceiver class]] options:nil];

    if ([receivers count] > 0)
    {
        if ([receivers count] != 1)
        {
            notifyNstPromise(handler, {}, "Drop one audio file");
            destination.deleteRecursively();
            return NO;
        }

        NSFilePromiseReceiver* receiver = [receivers firstObject];
        [receiver receivePromisedFilesAtDestination:destinationURL
                                            options:@{}
                                     operationQueue:context->queue
                                            reader:^(NSURL* fileURL, NSError* error)
        {
            if (error != nil)
                notifyNstPromise(handler, {}, juce::String::fromUTF8(
                    [[error localizedDescription] UTF8String]));
            else if (fileURL != nil)
                notifyNstPromise(handler, juce::File(juce::String::fromUTF8(
                    [[fileURL path] UTF8String])), {});
            else
                notifyNstPromise(handler, {}, "Promised audio file is missing");
        }];
        return YES;
    }

    // REAPER also uses the older NSDraggingInfo file-promise protocol on macOS.
    // The source writes the file into our destination when this is requested.
    JUCE_BEGIN_IGNORE_DEPRECATION_WARNINGS
    NSArray<NSString*>* names = [sender namesOfPromisedFilesDroppedAtDestination:destinationURL];
    JUCE_END_IGNORE_DEPRECATION_WARNINGS
    if ([names count] == 1)
    {
        auto name = juce::String::fromUTF8([[names firstObject] UTF8String]);
        // A sender controls the promised filename: never allow path traversal.
        name = juce::File::createLegalFileName(name);
        notifyNstPromise(handler, destination.getChildFile(name), {});
        return YES;
    }

    notifyNstPromise(handler, {}, "REAPER did not provide an audio file");
    destination.deleteRecursively();
    return NO;
}

Class getOrCreateNstDropSubclass(Class source)
{
    auto className = juce::String("AVA_NST_Drag_") + juce::String(class_getName(source));
    if (Class existing = objc_getClass(className.toRawUTF8()))
    {
        if (class_getSuperclass(existing) == source) return existing;
        className += juce::String("_") + juce::Uuid().toString().removeCharacters("-");
    }
    Class subclass = objc_allocateClassPair(source, className.toRawUTF8(), 0);
    if (subclass == Nil) return Nil;
    class_addMethod(subclass, @selector(draggingEntered:), (IMP) nstPromiseDragEntered, "Q@:@");
    class_addMethod(subclass, @selector(draggingUpdated:), (IMP) nstPromiseDragEntered, "Q@:@");
    class_addMethod(subclass, @selector(prepareForDragOperation:), (IMP) nstPromisePrepare, "c@:@");
    class_addMethod(subclass, @selector(performDragOperation:), (IMP) nstPromisePerform, "c@:@");
    objc_registerClassPair(subclass);
    return subclass;
}
}

namespace ava::modules::nst_drop
{
void installMacFilePromiseDrop(juce::Component& target,
                               std::function<void(const juce::File&, const juce::String&)> onFile)
{
    if (!target.isShowing()) return;
    auto* root = target.getTopLevelComponent();
    auto* view = root != nullptr ? static_cast<NSView*>(root->getWindowHandle()) : nil;
    if (view == nil) return;
    if (auto* existing = getNstPromiseContext(view))
    {
        for (const auto& handler : existing->handlers)
            if (handler.target.getComponent() == &target) return;
        existing->handlers.push_back({&target, std::move(onFile)});
        return;
    }

    const Class original = object_getClass(view);
    Class subclass = getOrCreateNstDropSubclass(original);
    if (subclass == Nil) return;
    auto* context = [[AVANSTFilePromiseContext alloc] init];
    context->handlers.push_back({&target, std::move(onFile)});
    objc_setAssociatedObject(view, &nstPromiseContextKey, context, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    [context release];
    object_setClass(view, subclass);

    NSMutableArray* types = [[view registeredDraggedTypes] mutableCopy];
    if (types == nil) types = [[NSMutableArray alloc] init];
    for (NSString* type in [NSFilePromiseReceiver readableDraggedTypes])
        if (![types containsObject:type]) [types addObject:type];
    JUCE_BEGIN_IGNORE_DEPRECATION_WARNINGS
    if (![types containsObject:NSFilesPromisePboardType])
        [types addObject:NSFilesPromisePboardType];
    JUCE_END_IGNORE_DEPRECATION_WARNINGS
    [view registerForDraggedTypes:types];
    [types release];
}

void uninstallMacFilePromiseDrop(juce::Component& target)
{
    auto* root = target.getTopLevelComponent();
    auto* view = root != nullptr ? static_cast<NSView*>(root->getWindowHandle()) : nil;
    if (view == nil) return;
    if (auto* context = getNstPromiseContext(view))
    {
        auto& handlers = context->handlers;
        handlers.erase(std::remove_if(handlers.begin(), handlers.end(),
            [&target](const AVANSTDropHandler& handler)
            {
                return handler.target.getComponent() == &target;
            }), handlers.end());
    }
}
}
