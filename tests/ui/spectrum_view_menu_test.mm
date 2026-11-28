// Spectrum view menu, narrow SESSION well (editor at its 1100 px minimum):
// the view chip ("Trace + Residual") must open a menu from which every view,
// including the two envelope views, can be picked with an ordinary click, and
// the source rows must switch the source while keeping the view.
//
// Probe mode (ATS_VIEW_MENU_PROBE=1) prints what each click did and writes
// window captures to $TMPDIR instead of asserting.

#include "../../src/ui/VisageEditor.h"
#include "../../src/ui/Editor.h"

#import <Cocoa/Cocoa.h>

#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>

namespace
{
[[noreturn]] void fail(const char* expression, int line)
{
    std::cerr << "spectrum_view_menu_test failed at line " << line << ": " << expression << '\n';
    std::abort();
}

#define REQUIRE(expression) ((expression) ? (void) 0 : fail(#expression, __LINE__))

struct State
{
    int popupShown = 0;
    int popupDismissed = 0;
    int selections = 0;
    int lastSource = -1;
    int lastMode = -1;
};

void onPopupShown(void* context) { ++static_cast<State*>(context)->popupShown; }
void onPopupDismissed(void* context) { ++static_cast<State*>(context)->popupDismissed; }
void onSpectrumModeSelected(void* context, int source, int mode)
{
    auto* state = static_cast<State*>(context);
    ++state->selections;
    state->lastSource = source;
    state->lastMode = mode;
}

void runFor(NSApplication* application, double seconds)
{
    NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:seconds];
    while ([deadline timeIntervalSinceNow] > 0.0)
    {
        NSEvent* event = [application nextEventMatchingMask:NSEventMaskAny
                                                  untilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]
                                                     inMode:NSDefaultRunLoopMode
                                                    dequeue:YES];
        if (event != nil)
            [application sendEvent:event];
        [[NSRunLoop currentRunLoop] runMode:NSDefaultRunLoopMode
                                 beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
    }
}
}

int main()
{
    @autoreleasepool
    {
        const bool probe = std::getenv("ATS_VIEW_MENU_PROBE") != nullptr;
        NSApplication* application = [NSApplication sharedApplication];
        [application finishLaunching];
        [application setActivationPolicy:NSApplicationActivationPolicyAccessory];

        constexpr CGFloat kWidth = 1100.0;
        constexpr CGFloat kHeight = 780.0;
        NSWindow* window = [[NSWindow alloc]
            initWithContentRect:NSMakeRect(60.0, 60.0, kWidth, kHeight)
                      styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskResizable)
                        backing:NSBackingStoreBuffered
                          defer:NO];
        [window makeKeyAndOrderFront:nil];
        [application activateIgnoringOtherApps:YES];

        State state;
        ats::ui::EditorEventSink sink;
        sink.context = &state;
        sink.popupShown = onPopupShown;
        sink.popupDismissed = onPopupDismissed;
        sink.spectrumModeSelected = onSpectrumModeSelected;

        NSView* host = [[NSView alloc] initWithFrame:NSMakeRect(0.0, 0.0, kWidth, kHeight)];
        [[window contentView] addSubview:host];
        auto editor = std::make_unique<ats::ui::VisageEditor>(sink);
        editor->setSize(static_cast<std::uint32_t>(kWidth), static_cast<std::uint32_t>(kHeight));
        REQUIRE(editor->setParent((__bridge void*) host));
        editor->show();
        runFor(application, 0.3);

        bool locked = false;
        if (CFDictionaryRef session = CGSessionCopyCurrentDictionary())
        {
            const auto value = static_cast<CFBooleanRef>(
                CFDictionaryGetValue(session, CFSTR("CGSSessionScreenIsLocked")));
            locked = value != nullptr && CFBooleanGetValue(value);
            CFRelease(session);
        }
        if (locked || !(window.occlusionState & NSWindowOcclusionStateVisible))
        {
            std::cout << "spectrum_view_menu_test: skipped (window not rendering)\n";
            return 77;
        }

        // Current, A and B loaded, so every view and source row is enabled.
        ats::ui::EditorSnapshot snapshot;
        snapshot.revision = 1;
        snapshot.sourceAvailable[0] = snapshot.sourceAvailable[1] = snapshot.sourceAvailable[2] = true;
        editor->setEditorSnapshot(snapshot);
        runFor(application, 0.2);

        NSView* view = (__bridge NSView*) editor->nativeHandle();
        const CGFloat viewHeight = view.bounds.size.height;
        int eventNumber = 100;
        auto send = [&](NSEventType type, CGFloat x, CGFloat y) {
            NSEvent* event = [NSEvent mouseEventWithType:type
                                                location:[view convertPoint:NSMakePoint(x, viewHeight - y) toView:nil]
                                           modifierFlags:0
                                               timestamp:0.0
                                            windowNumber:[window windowNumber]
                                                 context:nil
                                             eventNumber:eventNumber++
                                              clickCount:(type == NSEventTypeMouseMoved ? 0 : 1)
                                                pressure:(type == NSEventTypeLeftMouseUp ? 0.0 : 1.0)];
            switch (type)
            {
            case NSEventTypeMouseMoved: [view mouseMoved:event]; break;
            case NSEventTypeLeftMouseDown: [view mouseDown:event]; break;
            default: [view mouseUp:event]; break;
            }
        };
        // A human click: move, press, release, then let the run loop breathe.
        auto click = [&](CGFloat x, CGFloat y) {
            send(NSEventTypeMouseMoved, x, y);
            runFor(application, 0.05);
            send(NSEventTypeLeftMouseDown, x, y);
            runFor(application, 0.08);
            send(NSEventTypeLeftMouseUp, x, y);
            runFor(application, 0.25);
        };
        auto capture = [&](const std::string& name) {
            if (!probe)
                return;
            const char* tmp = std::getenv("TMPDIR");
            const auto path = std::string(tmp ? tmp : "/tmp") + "/viewmenu-" + name + ".png";
            const auto command = "screencapture -x -o -l " + std::to_string([window windowNumber]) + " '" + path + "'";
            (void) std::system(command.c_str());
            std::cout << "  capture " << path << '\n';
        };

        // Find the view chip on the well's first chrome row (y 139..161 at
        // 1280 px; the row height is fixed, its x depends on the left column).
        CGFloat chipX = -1.0;
        const CGFloat chipY = 150.0;
        for (CGFloat x = 200.0; x < 700.0 && chipX < 0.0; x += 10.0)
        {
            const auto before = state.popupShown;
            click(x, chipY);
            if (state.popupShown > before)
                chipX = x + 20.0; // a little inside the chip's left edge
            if (state.popupShown > state.popupDismissed)
            {
                send(NSEventTypeLeftMouseDown, 5.0, kHeight - 5.0); // dismiss outside
                send(NSEventTypeLeftMouseUp, 5.0, kHeight - 5.0);
                runFor(application, 0.3);
            }
        }
        std::cout << "chip found at x=" << chipX << '\n';
        REQUIRE(chipX > 0.0);

        // Nested menu: three source rows (Current, A, B), each opening a
        // submenu of the seven views beside it, its top level with the row.
        // List geometry (Visage palette): 22 px rows, 4 px padding, list top
        // 4 px below the chip (chip bottom = 161).
        constexpr CGFloat kListTop = 165.0;
        const auto rowY = [&](int row) { return kListTop + 4.0 + 22.0 * row + 11.0; };
        const auto move = [&](CGFloat x, CGFloat y) {
            send(NSEventTypeMouseMoved, x, y);
            runFor(application, 0.03);
        };
        constexpr const char* kViews[] { "Trace + Residual", "Partials", "Residual", "Iso 3D",
                                         "Iso 3D Residual", "Iso 3D Envelope", "Iso 3D Env (RDC)" };
        // Offsets probed from the chip: the submenu starts at the parent list's right edge.
        const CGFloat submenuX = chipX + (std::getenv("ATS_SUBMENU_DX") ? std::atof(std::getenv("ATS_SUBMENU_DX")) : 230.0);
        int failures = 0;
        for (int source = 0; source < 3; ++source)
            for (int mode = 0; mode < 7; ++mode)
            {
                if (mode == 2) continue; // no residual in this snapshot: disabled
                const auto shown = state.popupShown;
                const auto selections = state.selections;
                click(chipX, chipY);
                const bool opened = state.popupShown > shown;
                // Rest on the source row, then slide right along it into the submenu.
                const auto parentY = rowY(source);
                move(chipX, parentY);
                runFor(application, 0.35);
                for (CGFloat x = chipX; x <= submenuX; x += 12.0)
                    move(x, parentY);
                // Down inside the submenu to the view row (submenu top = parent row top).
                const auto targetY = parentY - 11.0 + 4.0 + 22.0 * mode + 11.0 - 4.0;
                for (CGFloat y = parentY; y <= targetY; y += 6.0)
                    move(submenuX, y);
                move(submenuX, targetY);
                runFor(application, 0.35);
                if (source == 1 && mode == 5) capture("nested-open");
                send(NSEventTypeLeftMouseDown, submenuX, targetY);
                runFor(application, 0.08);
                send(NSEventTypeLeftMouseUp, submenuX, targetY);
                runFor(application, 0.3);
                const bool picked = state.selections > selections && state.lastMode == mode
                    && state.lastSource == source;
                if (probe || !opened || !picked)
                    std::cout << "source " << source << " " << kViews[mode] << ": opened=" << opened
                              << " picked=" << picked << " last=" << state.lastSource << "/" << state.lastMode
                              << " shown=" << state.popupShown << " dismissed=" << state.popupDismissed << '\n';
                if (!opened || !picked)
                {
                    ++failures;
                    capture("fail-" + std::to_string(source) + "-" + std::to_string(mode));
                    send(NSEventTypeLeftMouseDown, 5.0, kHeight - 5.0);
                    send(NSEventTypeLeftMouseUp, 5.0, kHeight - 5.0);
                    runFor(application, 0.3);
                }
            }

        // A diagonal sweep from "Current" down-right to its "Iso 3D Envelope"
        // row crosses the A and B rows; at hand speed (well under Visage's
        // 400 ms hover pause) the Current submenu must stay open.
        {
            const auto selections = state.selections;
            click(chipX, chipY);
            const auto parentY = rowY(0);
            click(chipX, parentY); // clicking a source row opens its submenu at once
            const auto targetY = parentY - 11.0 + 4.0 + 22.0 * 5 + 11.0 - 4.0;
            constexpr int kSteps = 12;
            for (int step = 1; step <= kSteps; ++step)
            {
                const auto t = static_cast<CGFloat>(step) / kSteps;
                send(NSEventTypeMouseMoved, chipX + t * (submenuX - chipX), parentY + t * (targetY - parentY));
                runFor(application, 0.02);
            }
            runFor(application, 0.1);
            send(NSEventTypeLeftMouseDown, submenuX, targetY);
            runFor(application, 0.08);
            send(NSEventTypeLeftMouseUp, submenuX, targetY);
            runFor(application, 0.3);
            const bool picked = state.selections > selections && state.lastSource == 0 && state.lastMode == 5;
            if (probe || !picked) std::cout << "diagonal Current > Iso 3D Envelope: picked=" << picked
                                 << " last=" << state.lastSource << "/" << state.lastMode << '\n';
            if (!picked) { ++failures; capture("fail-diagonal"); }
        }

        editor.reset();
        if (probe)
        {
            std::cout << "spectrum_view_menu probe: " << failures << " failure(s)\n";
            return 0;
        }
        REQUIRE(failures == 0);
        std::cout << "spectrum_view_menu_test passed\n";
        return 0;
    }
}
