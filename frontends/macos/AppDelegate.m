/*
 * AppDelegate: builds the menu bar and main window, owns the session
 * lifecycle, and hosts the FujiNet configuration (WKWebView) and console
 * log windows. Mirrors the GNOME/KDE/Windows frontends over the same
 * intvsession API, with the native debugger window in
 * debugger/DebuggerWindow.m, the Controllers panel in
 * controllers/ControllersWindow.m and the ECS keyboard panel in
 * ecskbd/EcsKeyboardWindow.m.
 *
 * No Machine/Display/CPU radio menus, unlike the CoCo/ADAM/MSX macOS
 * ports: the Intellivision has one fixed configuration, matching the
 * GNOME/KDE/Windows frontends' own menu scope (View: Controllers/ECS Keyboard/
 * Fullscreen/Debugger; FujiNet: Configuration/Console Log).
 *
 * NOT BUILT OR RUN-VERIFIED -- see main.m's file header.
 *
 * Copyright (C) 2026 Thomas Cherryhomes
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#import "AppDelegate.h"

#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <WebKit/WebKit.h>

#import "DisplayView.h"
#import "help/HelpWindow.h"
#import "debugger/DebuggerWindow.h"
#import "controllers/ControllersWindow.h"
#import "SettingsWindow.h"
#import "ecskbd/EcsKeyboardWindow.h"

#include <stdlib.h>
#include <string.h>

/* How long a message (a gamepad coming or going) stays over the picture. */
#define INTV_TOAST_SECONDS 3.0

@interface AppDelegate () <NSWindowDelegate, WKUIDelegate>
- (void)showToast:(NSString *)text;
@end

@implementation AppDelegate {
    intvsession *_session;
    NSWindow *_window;
    DisplayView *_display;
    id<NSObject> _activity;          /* no App Nap, no timer coalescing while we run */
    NSWindow *_configWindow;
    NSWindow *_logWindow;
    NSTextView *_logView;
    NSTimer *_logTimer;
    IntvSettingsWindow *_settings;
    BOOL _terminating;
    NSTimer *_sysactTimer;
    NSView *_noRoms;
    NSTextField *_toast;             /* the hot-plug message over the picture */
    unsigned _toastGeneration;       /* the pads' generation the toast has seen */
    NSUInteger _toastSerial;
}

- (instancetype)initWithSession:(intvsession *)session
{
    self = [super init];
    if (self)
        _session = session;
    return self;
}

/* Stops and restarts the session with intvsession_default_opts() re-read
 * from the settings store -- the "apply" side of a Settings window change
 * to ECS/Intellivoice/video standard, matching the GNOME/KDE/Windows
 * frontends' own restart helpers. */
- (void)restartSession
{
    if (_terminating) return;
    intvsession_start_opts opts;
    intvsession_stop(_session);
    if (!intvsession_has_system_roms(_session))
        return; /* the No BIOS page is showing; an import starts it */
    intvsession_default_opts(_session, &opts);
    if (intvsession_start(_session, &opts) != 0) {
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = @"FujiNet Go Intv";
        alert.informativeText =
            [NSString stringWithUTF8String:intvsession_last_error(_session)];
        [alert runModal];
    }
}

/* ---- BIOS import ---------------------------------------------------------- */

/* In place of the picture until the Executive and Graphics ROMs are there. */
- (NSView *)buildNoRoms:(NSRect)frame
{
    NSImageView *icon =
        [NSImageView imageViewWithImage:[NSApp applicationIconImage]];
    [icon.widthAnchor constraintEqualToConstant:96].active = YES;
    [icon.heightAnchor constraintEqualToConstant:96].active = YES;
    NSTextField *title = [NSTextField labelWithString:@"No Intellivision BIOS"];
    title.font = [NSFont boldSystemFontOfSize:22];
    NSTextField *desc = [NSTextField
        wrappingLabelWithString:
            @"The Intellivision Executive and Graphics ROMs are not part of "
            @"the app. Import the ones you have \u2014 exec.bin and grom.bin, "
            @"a zip such as MAME\u2019s intv set, or a folder \u2014 and the "
            @"Intellivision starts."];
    desc.alignment = NSTextAlignmentCenter;
    desc.textColor = NSColor.secondaryLabelColor;
    desc.preferredMaxLayoutWidth = 460;
    [desc.widthAnchor constraintEqualToConstant:460].active = YES;
    NSButton *files = [NSButton buttonWithTitle:@"Import BIOS\u2026"
                                         target:self
                                         action:@selector(importBios:)];
    files.bezelColor = NSColor.controlAccentColor;
    files.keyEquivalent = @"\r";
    NSButton *folder = [NSButton buttonWithTitle:@"Import a Folder\u2026"
                                          target:self
                                          action:@selector(importBiosFromFolder:)];
    NSButton *helpBtn = IntvHelpButton(@"nobios");
    NSStackView *buttons =
        [NSStackView stackViewWithViews:@[ files, folder, helpBtn ]];
    buttons.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    buttons.spacing = 12;
    NSStackView *column =
        [NSStackView stackViewWithViews:@[ icon, title, desc, buttons ]];
    column.orientation = NSUserInterfaceLayoutOrientationVertical;
    column.alignment = NSLayoutAttributeCenterX;
    column.spacing = 14;
    column.translatesAutoresizingMaskIntoConstraints = NO;

    NSView *page = [[NSView alloc] initWithFrame:frame];
    page.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [page addSubview:column];
    [column.centerXAnchor constraintEqualToAnchor:page.centerXAnchor].active =
        YES;
    [column.centerYAnchor constraintEqualToAnchor:page.centerYAnchor].active =
        YES;
    return page;
}

/* The picture while the machine can run, else the No-BIOS page. */
- (void)showPage
{
    BOOL ok = intvsession_is_running(_session) ||
              intvsession_has_system_roms(_session);
    _display.hidden = !ok;
    _noRoms.hidden = ok;
    IntvSetHelpContext(_window, ok ? @"main" : @"nobios");
    if (ok)
        [_window makeFirstResponder:_display];
}


/* (Re)starts the machine once its ROMs are there. A running session has to be
 * stopped and started again for new ROMs to take effect. */
- (void)startMachine
{
    if (intvsession_has_system_roms(_session))
        [self restartSession];
    [self showPage];
}

/* Each chosen path through the import, then one alert says what came of it. */
- (void)importBiosURLs:(NSArray<NSURL *> *)urls
{
    NSMutableArray<NSString *> *log = [NSMutableArray array];
    int imported = 0;
    for (NSURL *u in urls) {
        char msg[1024];
        msg[0] = '\0';
        if (intvsession_rom_import(_session, u.fileSystemRepresentation, msg,
                                   (int)sizeof msg) == 0)
            imported++;
        if (msg[0])
            [log addObject:[NSString stringWithFormat:@"%@: %s",
                                                      u.lastPathComponent, msg]];
    }
    if (imported)
        [self startMachine];
    [_settings refreshRoms];
    if (log.count) {
        NSAlert *a = [[NSAlert alloc] init];
        a.messageText = imported ? @"BIOS Imported" : @"Nothing Imported";
        a.informativeText = [log componentsJoinedByString:@"\n"];
        [a runModal];
    }
}

- (void)importBiosChoosingFolder:(BOOL)folder
{
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.message = folder
                        ? @"Import BIOS from a Folder (MAME\u2019s intv set works)"
                        : @"Import BIOS: ROM images, zips or folders";
    panel.canChooseDirectories = YES;
    panel.canChooseFiles = !folder;
    panel.allowsMultipleSelection = !folder;
    if (!folder) {
        NSMutableArray<UTType *> *types = [NSMutableArray array];
        for (NSString *e in @[ @"zip", @"rom", @"bin" ]) {
            UTType *t = [UTType typeWithFilenameExtension:e];
            if (t)
                [types addObject:t];
        }
        [types addObject:UTTypeData];
        panel.allowedContentTypes = types;
    }
    if ([panel runModal] != NSModalResponseOK || panel.URLs.count == 0)
        return;
    [self importBiosURLs:panel.URLs];
}

- (void)importBios:(id)sender
{
    (void)sender;
    [self importBiosChoosingFolder:NO];
}

- (void)importBiosFromFolder:(id)sender
{
    (void)sender;
    [self importBiosChoosingFolder:YES];
}

/* ---- SD host ------------------------------------------------------------- */

- (void)importCartToSd:(id)sender
{
    (void)sender;
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.message = @"Import a cartridge to the SD host";
    panel.allowsMultipleSelection = YES;
    NSMutableArray<UTType *> *types = [NSMutableArray array];
    for (NSString *e in @[ @"rom", @"bin", @"int", @"itv", @"cfg", @"zip" ]) {
        UTType *t = [UTType typeWithFilenameExtension:e];
        if (t)
            [types addObject:t];
    }
    [types addObject:UTTypeData];
    panel.allowedContentTypes = types;
    if ([panel runModal] != NSModalResponseOK || panel.URLs.count == 0)
        return;

    NSUInteger ok = 0;
    NSString *firstName = nil;
    for (NSURL *u in panel.URLs) {
        char dest[1024];
        dest[0] = '\0';
        if (intvsession_import_cart_to_sd(_session, u.fileSystemRepresentation,
                                          dest, (int)sizeof dest) != 0) {
            NSAlert *a = [[NSAlert alloc] init];
            a.messageText = @"Import failed";
            a.informativeText = [NSString
                stringWithUTF8String:intvsession_last_error(_session)];
            [a runModal];
            continue;
        }
        if (!ok)
            firstName = u.lastPathComponent;
        ok++;
    }
    if (!ok)
        return;
    NSAlert *a = [[NSAlert alloc] init];
    a.messageText = ok == 1 ? @"Cartridge Imported" : @"Cartridges Imported";
    a.informativeText =
        ok == 1 ? [NSString stringWithFormat:
                                @"%@ is on the SD host. Boot it from CONFIG.",
                                firstName]
                : [NSString stringWithFormat:@"%lu files are on the SD host. "
                                             @"Boot them from CONFIG.",
                                             (unsigned long)ok];
    [a runModal];
}

- (void)openSdFolder:(id)sender
{
    (void)sender;
    const char *p = intvsession_sd_path(_session);
    if (!p || !*p)
        return;
    [[NSFileManager defaultManager]
              createDirectoryAtPath:@(p)
        withIntermediateDirectories:YES
                         attributes:nil
                              error:nil];
    [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:@(p)]];
}

/* ---- actions ------------------------------------------------------------ */

- (void)showControllers:(id)sender
{
    (void)sender;
    [IntvControllersWindow toggleWithSession:_session];
}

- (void)showEcsKeyboard:(id)sender
{
    (void)sender;
    [EcsKeyboardWindow toggleForSession:_session];
}

- (void)resetToConfig:(id)sender
{
    (void)sender;
    if (intvsession_reset_to_config(_session) != 0) {
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = @"FujiNet Go Intv";
        alert.informativeText =
            [NSString stringWithUTF8String:intvsession_last_error(_session)];
        [alert runModal];
    }
}

- (void)resetGame:(id)sender
{
    (void)sender;
    if (intvsession_reset_game(_session) != 0) {
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = @"FujiNet Go Intv";
        alert.informativeText =
            [NSString stringWithUTF8String:intvsession_last_error(_session)];
        [alert runModal];
    }
}

/* Drains intvsession_sysaction_take -- the one caller that can't fire a
 * sysaction directly is gamepad_sdl.c's SDL thread (queuing RESET_CONFIG so
 * it never joins itself); this, the UI thread, fires each on the tick
 * below. The Controllers panel's RESET and system buttons are queued here too,
 * so a failure is reported in one place. Lives on the app delegate rather than
 * the panel: the panel hides rather than closes but is hidden far more often
 * than shown, and a gamepad-bound sysaction has to keep working regardless.
 * Handles all three actions (Reset Game, Reset to CONFIG, Stop in debugger). */
- (void)drainSysactions
{
    intvsession_sysaction a;
    while (intvsession_sysaction_take(_session, &a)) {
        if (intvsession_sysaction_fire(_session, a) != 0) {
            NSAlert *alert = [[NSAlert alloc] init];
            alert.messageText = @"FujiNet Go Intv";
            alert.informativeText = [NSString
                stringWithUTF8String:intvsession_last_error(_session)];
            [alert runModal];
            continue;
        }
        switch (a) {
        case INTVSESSION_SYSACT_DEBUG_STOP:
            /* the machine is stopping; the debugger window follows the stop */
            [DebuggerWindow showForSession:_session];
            break;
        case INTVSESSION_SYSACT_RESET_GAME:
        case INTVSESSION_SYSACT_RESET_CONFIG:
        default:
            break;
        }
    }
}

/* A message over the top of the picture that fades (a gamepad coming or
 * going). A newer message restarts the clock; hidden when faded, so it never
 * takes a click. */
- (void)showToast:(NSString *)text
{
    if (!text || !_toast) return;
    _toast.stringValue = text;
    _toast.hidden = NO;
    _toast.alphaValue = 1.0;
    const NSUInteger serial = ++_toastSerial;
    __weak AppDelegate *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(INTV_TOAST_SECONDS * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
        AppDelegate *strongSelf = weakSelf;
        if (!strongSelf || serial != strongSelf->_toastSerial) return;
        [NSAnimationContext runAnimationGroup:^(NSAnimationContext *ctx) {
            ctx.duration = 0.5;
            strongSelf->_toast.animator.alphaValue = 0.0;
        } completionHandler:^{
            if (serial == strongSelf->_toastSerial) strongSelf->_toast.hidden = YES;
        }];
    });
}

/* Pads coming and going: the panels read them again, the picture says so. */
- (void)checkGamepadEvents
{
    const unsigned gen = intvsession_gamepad_generation(_session);
    if (gen == _toastGeneration) return;
    _toastGeneration = gen;
    char msg[160];
    msg[0] = '\0';
    if (intvsession_gamepad_last_event(_session, msg, (int)sizeof msg) > 0)
        [self showToast:[NSString stringWithUTF8String:msg]];
    [IntvControllersWindow refresh];
}

- (void)showFujiNetConfig:(id)sender
{
    (void)sender;
    if (intvsession_fujinet_external(_session)) {
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = @"FujiNet is external";
        alert.informativeText = @"Use the web UI of the FujiNet instance "
                                @"this app dials.";
        [alert runModal];
        return;
    }
    if (_configWindow) {
        [_configWindow makeKeyAndOrderFront:nil];
        return;
    }
    NSRect frame = NSMakeRect(0, 0, 1000, 760);
    /* Miniaturizable so Window ▸ Minimize (and the yellow button) apply to
     * the auxiliary windows too, not just the machine window -- matches
     * the CoCo/ADAM ports' own reasoning. */
    _configWindow = [[NSWindow alloc]
        initWithContentRect:frame
                  styleMask:NSWindowStyleMaskTitled |
                            NSWindowStyleMaskClosable |
                            NSWindowStyleMaskMiniaturizable |
                            NSWindowStyleMaskResizable
                    backing:NSBackingStoreBuffered
                      defer:NO];
    _configWindow.title = @"FujiNet Configuration";
    _configWindow.releasedWhenClosed = NO;
    WKWebView *web = [[WKWebView alloc] initWithFrame:frame];
    web.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    web.UIDelegate = self;
    NSString *url =
        [NSString stringWithUTF8String:intvsession_fujinet_webui_url(_session)];
    [web loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:url]]];
    _configWindow.contentView = web;
    [_configWindow center];
    [_configWindow makeKeyAndOrderFront:nil];
}

/* The FujiNet web UI's OneDrive/Google Drive "Authorize" buttons open the
 * provider's consent page via window.open(). WKWebView has no popup window
 * of its own to show it in unless a UIDelegate supplies one, so hand the URL
 * to the system browser instead: Google and Microsoft both reject OAuth
 * flows from an embedded webview's user-agent anyway. Matches the CoCo/ADAM
 * ports' own webView:createWebViewWithConfiguration:. */
- (WKWebView *)webView:(WKWebView *)webView
    createWebViewWithConfiguration:(WKWebViewConfiguration *)configuration
               forNavigationAction:(WKNavigationAction *)navigationAction
                    windowFeatures:(WKWindowFeatures *)windowFeatures
{
    (void)webView;
    (void)configuration;
    (void)windowFeatures;
    if (navigationAction.request.URL)
        [[NSWorkspace sharedWorkspace] openURL:navigationAction.request.URL];
    return nil;
}

- (void)showFujiNetLog:(id)sender
{
    (void)sender;
    if (intvsession_fujinet_external(_session)) {
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = @"FujiNet is external";
        alert.informativeText = @"Its console output is in the process "
                                @"that is running it.";
        [alert runModal];
        return;
    }
    if (_logWindow) {
        [_logWindow makeKeyAndOrderFront:nil];
        return;
    }
    NSRect frame = NSMakeRect(0, 0, 820, 560);
    _logWindow = [[NSWindow alloc]
        initWithContentRect:frame
                  styleMask:NSWindowStyleMaskTitled |
                            NSWindowStyleMaskClosable |
                            NSWindowStyleMaskMiniaturizable |
                            NSWindowStyleMaskResizable
                    backing:NSBackingStoreBuffered
                      defer:NO];
    _logWindow.title = @"FujiNet Console Log";
    _logWindow.releasedWhenClosed = NO;

    NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 36, 820, 524)];
    scroll.hasVerticalScroller = YES;
    scroll.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    _logView = [[NSTextView alloc] initWithFrame:frame];
    _logView.editable = NO;
    _logView.font = [NSFont monospacedSystemFontOfSize:11
                                                weight:NSFontWeightRegular];
    scroll.documentView = _logView;
    {
        /* the log over a strip with the Help button */
        NSView *box = [[NSView alloc] initWithFrame:frame];
        NSButton *help = IntvHelpButton(@"fujilog");
        [help setFrameOrigin:NSMakePoint(10, 6)];
        help.autoresizingMask = NSViewMaxXMargin | NSViewMaxYMargin;
        [box addSubview:scroll];
        [box addSubview:help];
        _logWindow.contentView = box;
    }
    IntvSetHelpContext(_logWindow, @"fujilog");

    _logTimer = [NSTimer
        scheduledTimerWithTimeInterval:1.0
                               repeats:YES
                                 block:^(NSTimer *timer) {
                                   (void)timer;
                                   [self refreshLog];
                                 }];
    [self refreshLog];
    [_logWindow center];
    [_logWindow makeKeyAndOrderFront:nil];
}

- (void)refreshLog
{
    static char buf[128 * 1024];
    int n = intvsession_fujinet_copy_log(_session, buf, sizeof(buf));
    NSString *text = n > 0 ? [NSString stringWithUTF8String:buf]
                           : @"(no FujiNet output yet)";
    if (text)
        _logView.string = text;
    [_logView scrollToEndOfDocument:nil];
}

- (void)showDebugger:(id)sender
{
    (void)sender;
    [DebuggerWindow showForSession:_session];
}

/* ---- settings (SettingsWindow.m) --------------------------------------------- */

- (void)showSettings:(id)sender
{
    (void)sender;
    if (!_settings) {
        __weak AppDelegate *weakSelf = self;
        _settings = [[IntvSettingsWindow alloc] initWithSession:_session];
        _settings.onControls = ^(BOOL open) { [weakSelf controls:open]; };
        _settings.onInput = ^{ [IntvControllersWindow refresh]; };
        _settings.onKeyboard = ^{ [EcsKeyboardWindow refresh]; };
        _settings.onWebUI = ^{ [weakSelf showFujiNetConfig:nil]; };
        _settings.onImport = ^(BOOL folder) { [weakSelf importBiosChoosingFolder:folder]; };
        _settings.onRestart = ^{ [weakSelf restartSession]; };
    }
    [_settings show];
}

/* The Settings window's Open Controllers and Reset Controls. */
- (void)controls:(BOOL)open
{
    if (open) [IntvControllersWindow showWithSession:_session];
    else [IntvControllersWindow refresh];
}

/* ---- menus ---------------------------------------------------------------- */

- (NSMenuItem *)item:(NSString *)title action:(SEL)sel key:(NSString *)key
{
    NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:title
                                                  action:sel
                                           keyEquivalent:key];
    item.target = self;
    return item;
}

- (void)buildMenus
{
    NSString *appName = @"FujiNet Go Intv";
    NSMenu *menubar = [[NSMenu alloc] init];

    /* A menu bar built in code gets nothing for free: the standard items
     * every Mac app is expected to have (Services, Hide/Hide Others/Show
     * All, Minimize/Zoom, the window list) exist only if they are added
     * here -- and Services and the window list stay empty until AppKit is
     * told which menus they belong to (servicesMenu / windowsMenu). */
    NSMenuItem *appItem = [[NSMenuItem alloc] init];
    NSMenu *appMenu = [[NSMenu alloc] init];
    [appMenu addItemWithTitle:[@"About " stringByAppendingString:appName]
                       action:@selector(orderFrontStandardAboutPanel:)
                keyEquivalent:@""];
    [appMenu addItem:[NSMenuItem separatorItem]];

    [appMenu addItem:[self item:@"Settings…"
                         action:@selector(showSettings:)
                            key:@","]];
    [appMenu addItem:[NSMenuItem separatorItem]];

    NSMenu *servicesMenu = [[NSMenu alloc] initWithTitle:@"Services"];
    NSMenuItem *servicesItem = [appMenu addItemWithTitle:@"Services"
                                                  action:NULL
                                           keyEquivalent:@""];
    servicesItem.submenu = servicesMenu;
    NSApp.servicesMenu = servicesMenu;
    [appMenu addItem:[NSMenuItem separatorItem]];

    [appMenu addItemWithTitle:[@"Hide " stringByAppendingString:appName]
                       action:@selector(hide:)
                keyEquivalent:@"h"];
    NSMenuItem *hideOthers =
        [appMenu addItemWithTitle:@"Hide Others"
                           action:@selector(hideOtherApplications:)
                    keyEquivalent:@"h"];
    hideOthers.keyEquivalentModifierMask =
        NSEventModifierFlagOption | NSEventModifierFlagCommand;
    [appMenu addItemWithTitle:@"Show All"
                       action:@selector(unhideAllApplications:)
                keyEquivalent:@""];
    [appMenu addItem:[NSMenuItem separatorItem]];

    [appMenu addItemWithTitle:[@"Quit " stringByAppendingString:appName]
                       action:@selector(terminate:)
                keyEquivalent:@"q"];
    appItem.submenu = appMenu;
    [menubar addItem:appItem];

    NSMenuItem *fujiItem = [[NSMenuItem alloc] init];
    NSMenu *fuji = [[NSMenu alloc] initWithTitle:@"FujiNet"];
    /* No keyEquivalent here, deliberately: Backspace is a *remappable*
     * default (core/src/bindings.c), not a fixed accelerator like Cmd+R
     * below. AppKit's -performKeyEquivalent: chain runs before a window's
     * own -keyDown:, so binding one here would fire Reset Game on plain
     * Backspace forever, even after a Controllers window Map-mode remap moved
     * that action to a different key. The mouse-clickable menu entry is
     * enough; the real trigger is IntvForwardKeyEvent's MAP_SYSACT dispatch
     * (IntvKeyForward.m), which honours whatever the user has actually
     * bound. */
    [fuji addItem:[self item:@"Reset Game (Backspace)"
                      action:@selector(resetGame:)
                         key:@""]];
    [fuji addItem:[self item:@"Reset to CONFIG"
                      action:@selector(resetToConfig:)
                         key:@"r"]];
    [fuji addItem:[self item:@"Configuration…"
                      action:@selector(showFujiNetConfig:)
                         key:@""]];
    [fuji addItem:[self item:@"Console Log…"
                      action:@selector(showFujiNetLog:)
                         key:@""]];
    fujiItem.submenu = fuji;
    [menubar addItem:fujiItem];

    NSMenuItem *machineItem = [[NSMenuItem alloc] init];
    NSMenu *machineMenu = [[NSMenu alloc] initWithTitle:@"Machine"];
    [machineMenu addItem:[self item:@"Import BIOS\u2026"
                             action:@selector(importBios:)
                                key:@""]];
    [machineMenu addItem:[self item:@"Import BIOS from a Folder\u2026"
                             action:@selector(importBiosFromFolder:)
                                key:@""]];
    [machineMenu addItem:[NSMenuItem separatorItem]];
    [machineMenu addItem:[self item:@"Import Cartridge to SD\u2026"
                             action:@selector(importCartToSd:)
                                key:@""]];
    [machineMenu addItem:[self item:@"Open SD Folder"
                             action:@selector(openSdFolder:)
                                key:@""]];
    machineItem.submenu = machineMenu;
    [menubar addItem:machineItem];

    /* View: Controllers, ECS Keyboard, Fullscreen, Debugger -- matching the GNOME/KDE/Windows
     * frontends' own View menu exactly (no Machine/Display/CPU groups). */
    NSMenuItem *viewItem = [[NSMenuItem alloc] init];
    NSMenu *view = [[NSMenu alloc] initWithTitle:@"View"];
    NSMenuItem *controllers =
        [self item:@"Controllers (F9)"
             action:@selector(showControllers:)
                key:[NSString stringWithFormat:@"%C", (unichar)NSF9FunctionKey]];
    controllers.keyEquivalentModifierMask = 0;
    [view addItem:controllers];
    NSMenuItem *ecsKeyboard =
        [self item:@"ECS Keyboard (F10)"
             action:@selector(showEcsKeyboard:)
                key:[NSString stringWithFormat:@"%C",
                              (unichar)NSF10FunctionKey]];
    ecsKeyboard.keyEquivalentModifierMask = 0;
    [view addItem:ecsKeyboard];
    NSMenuItem *fs = [view addItemWithTitle:@"Toggle Full Screen"
                                     action:@selector(toggleFullScreen:)
                              keyEquivalent:@"f"];
    fs.keyEquivalentModifierMask =
        NSEventModifierFlagControl | NSEventModifierFlagCommand;
    NSMenuItem *dbg =
        [self item:@"Debugger"
             action:@selector(showDebugger:)
                key:[NSString stringWithFormat:@"%C",
                              (unichar)NSF12FunctionKey]];
    dbg.keyEquivalentModifierMask = 0;
    [view addItem:dbg];
    viewItem.submenu = view;
    [menubar addItem:viewItem];

    /* Window menu. AppKit appends the list of open windows (the main
     * window, the debugger, the controllers, the FujiNet console log) to
     * whichever menu is handed to windowsMenu, and manages their check
     * marks -- that list is what "show or hide windows" means to a Mac
     * user. */
    NSMenuItem *windowItem = [[NSMenuItem alloc] init];
    NSMenu *windowMenu = [[NSMenu alloc] initWithTitle:@"Window"];
    /* Close lives here rather than in a File menu: there is no File menu,
     * and the debugger / config / log / controllers windows need a keyboard
     * close. */
    [windowMenu addItemWithTitle:@"Close"
                          action:@selector(performClose:)
                   keyEquivalent:@"w"];
    [windowMenu addItemWithTitle:@"Minimize"
                          action:@selector(performMiniaturize:)
                   keyEquivalent:@"m"];
    [windowMenu addItemWithTitle:@"Zoom"
                          action:@selector(performZoom:)
                   keyEquivalent:@""];
    [windowMenu addItem:[NSMenuItem separatorItem]];
    [windowMenu addItemWithTitle:@"Bring All to Front"
                          action:@selector(arrangeInFront:)
                   keyEquivalent:@""];
    windowItem.submenu = windowMenu;
    [menubar addItem:windowItem];
    NSApp.windowsMenu = windowMenu;

    NSMenuItem *helpItem = [[NSMenuItem alloc] init];
    NSMenu *help = [[NSMenu alloc] initWithTitle:@"Help"];
    /* openHelp:, not showHelp: (AppKit's: "Help isn't available") */
    [help addItem:[self item:@"FujiNet Go Intv Help" action:@selector(openHelp:) key:@"?"]];
    helpItem.submenu = help;
    [menubar addItem:helpItem];

    NSApp.mainMenu = menubar;
    NSApp.helpMenu = help;
    /* the Help menu's search field finds the Help's sections too */
    [NSApp registerUserInterfaceItemSearchHandler:[IntvHelpWindow shared]];
}

/* For the window in front: Settings, the debugger's tab ... */
- (void)openHelp:(id)sender
{
    (void)sender;
    [[IntvHelpWindow shared] showFor:[NSApp keyWindow]];
}

/* ---- lifecycle --------------------------------------------------------------- */

- (void)applicationDidFinishLaunching:(NSNotification *)note
{
    (void)note;

    /* An emulator is latency-critical work: App Nap must not throttle the
     * machine thread or coalesce its timers when the window is behind
     * another, and Game Mode (Info.plist) asks the system to favour it. */
    _activity = [[NSProcessInfo processInfo]
        beginActivityWithOptions:(NSActivityUserInitiated | NSActivityLatencyCritical)
                          reason:@"Emulating an Intellivision"];
    [self buildMenus];

    /* 4:3 content area plus room for the title bar -- matches the display's
     * own letterbox aspect (DisplayView.m) instead of the raw 160x200
     * frame buffer's portrait shape, so the window doesn't open with big
     * black bars top and bottom. Same reasoning as GNOME's window.c. */
    NSRect frame = NSMakeRect(0, 0, 800, 650);
    _window = [[NSWindow alloc]
        initWithContentRect:frame
                  styleMask:NSWindowStyleMaskTitled |
                            NSWindowStyleMaskClosable |
                            NSWindowStyleMaskMiniaturizable |
                            NSWindowStyleMaskResizable
                    backing:NSBackingStoreBuffered
                      defer:NO];
    _window.title = @"FujiNet Go Intv";
    /* Full screen is where Game Mode (Info.plist) engages. */
    _window.collectionBehavior = NSWindowCollectionBehaviorFullScreenPrimary;

    _display = [[DisplayView alloc] initWithSession:_session];
    _display.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    _display.frame = ((NSView *)_window.contentView).bounds;
    [_window.contentView addSubview:_display];
    _noRoms = [self buildNoRoms:((NSView *)_window.contentView).bounds];
    [_window.contentView addSubview:_noRoms];

    /* The toast: a label over the top of the picture that fades. Hidden when
     * faded, so it never takes a click. */
    _toast = [NSTextField labelWithString:@""];
    _toast.font = [NSFont boldSystemFontOfSize:13];
    _toast.textColor = NSColor.whiteColor;
    _toast.drawsBackground = YES;
    _toast.backgroundColor = [NSColor colorWithWhite:0.0 alpha:0.7];
    _toast.alignment = NSTextAlignmentCenter;
    _toast.alphaValue = 0.0;
    _toast.hidden = YES;
    {
        const NSRect bounds = ((NSView *)_window.contentView).bounds;
        _toast.frame = NSMakeRect(0, bounds.size.height - 34, bounds.size.width, 26);
    }
    _toast.autoresizingMask = NSViewWidthSizable | NSViewMinYMargin;
    [_window.contentView addSubview:_toast];

    [_window center];
    [_window makeKeyAndOrderFront:nil];
    [_window makeFirstResponder:_display];
    [_display start];
    [self showPage];

    /* ~100ms: fast enough that a gamepad press feels immediate, cheap
     * enough to run for the app's whole lifetime. See -drainSysactions's
     * own comment. It also watches the pads coming and going. */
    _toastGeneration = intvsession_gamepad_generation(_session);
    __weak AppDelegate *weakSelf = self;
    _sysactTimer = [NSTimer scheduledTimerWithTimeInterval:0.1
                                                     repeats:YES
                                                       block:^(NSTimer *timer) {
                                                         (void)timer;
                                                         [weakSelf drainSysactions];
                                                         [weakSelf checkGamepadEvents];
                                                       }];

    /* Developer affordance shared with the other frontends. */
    if (getenv("INTV_OPEN_DEBUGGER"))
        [DebuggerWindow showForSession:_session];
    if (getenv("INTV_OPEN_KEYPAD") || getenv("INTV_OPEN_CONTROLLERS"))
        [IntvControllersWindow toggleWithSession:_session];
}

- (void)applicationWillTerminate:(NSNotification *)note
{
    (void)note;
    _terminating = YES;
    [_logTimer invalidate];
    [_sysactTimer invalidate];
    [_display stop];
    if (_activity) {
        [[NSProcessInfo processInfo] endActivity:_activity];
        _activity = nil;
    }
    intvsession_stop(_session);
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:
    (NSApplication *)sender
{
    (void)sender;
    return YES;
}

@end
