/*
 * IntvSettingsWindow -- see SettingsWindow.h.
 *
 * Same keys and defaults as the other frontends' Preferences, so a machine
 * configured in one comes up the same in another. The ECS keyboard and the
 * hand controller a gamepad plays on apply at once; everything else restarts
 * the session when the window closes.
 *
 * Copyright (C) 2026 Thomas Cherryhomes
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#import "SettingsWindow.h"

#import "help/HelpWindow.h"

FUJI_SETTINGS_STORE(store, intvsession);

static int sideOf(void *session, int pad) { return intvsession_gamepad_effective_side(session, pad); }
FUJI_SETTINGS_PADS_NO_PORT(pads, intvsession, sideOf);
FUJI_SETTINGS_ROMS(roms, intvsession);

@implementation IntvSettingsWindow {
    intvsession *_session;
    NSPopUpButton *_ecs;
    NSGridRow *_ecsNote;
}

+ (NSArray<NSString *> *)paneNames
{
    return @[ @"Machine", @"Input", @"FujiNet", @"ROMs" ];
}

- (instancetype)initWithSession:(intvsession *)session
{
    self = [super initWithSession:session store:&store pads:&pads];
    if (!self) return nil;
    _session = session;
    return self;
}

- (NSButton *)helpButton { return IntvHelpButton(nil); }
- (void)setHelpContext:(NSString *)context { IntvSetHelpContext(self.window, context); }

/* The default keys and gamepad buttons, and every gamepad back on Automatic. */
- (void)resetBindings
{
    intvsession_bindings_reset(_session);
    for (int i = 0; i < intvsession_gamepad_count(_session); i++)
        intvsession_gamepad_assign(_session, i, -1);
}

- (void)set:(NSString *)key value:(int)value
{
    if (![key isEqual:@"keyboard_mode"]) {
        [super set:key value:value];
        return;
    }
    intvsession_set_int(_session, "keyboard_mode", value);
    if (!value) intvsession_ecs_keys_clear(_session);    /* anything still held is let go */
    if (_onKeyboard) _onKeyboard();
}

/* ---- Machine ------------------------------------------------------------- */

- (void)refreshRoms
{
    [super refreshRoms];
    if (!self.built) return;
    const BOOL have = intvsession_has_ecs_rom(_session) != 0;
    _ecs.enabled = have;
    [FujiSettingsForm setNote:_ecsNote text:have
        ? @"The Entertainment Computer System: a second pair of controllers, its keyboard and more sound."
        : @"The Entertainment Computer System needs its ROM, ecs.bin: import it in ROMs."];
    [self fitWindow];
}

- (NSView *)buildMachinePane
{
    FujiSettingsForm *form = [self form];
    NSArray<NSString *> *modes = FujiSettingsNames(intvsession_hw_mode_name);
    _ecs = [self popUp:modes key:@"ecs" fallback:INTVSESSION_HW_AUTO];
    [form addLabel:@"ECS" control:_ecs];
    _ecsNote = [form addNote:@""];
    [form addLabel:@"Intellivoice" control:[self popUp:modes key:@"ivoice" fallback:INTVSESSION_HW_AUTO]];
    [form addLabel:@"Video Standard" control:[self popUp:FujiSettingsNames(intvsession_video_name)
                                                     key:@"video_standard"
                                                fallback:INTVSESSION_VIDEO_NTSC]];
    [form beginGroup];
    [form addNote:@"These restart the session when this window closes."];
    return form;
}

/* ---- Input --------------------------------------------------------------- */

/* Left and Right, and with the ECS on, ECS Left and ECS Right. */
- (NSArray<NSString *> *)sides
{
    NSMutableArray<NSString *> *sides = [NSMutableArray arrayWithObject:@"Automatic"];
    for (int side = 0; side < (intvsession_ecs_on(_session) ? 4 : 2); side++)
        [sides addObject:@(intvsession_pad_side_name((intvsession_pad_side)side))];
    return sides;
}

- (NSView *)buildInputPane
{
    FujiSettingsForm *form = [self form];
    [form addLabel:nil control:[self box:@"The keyboard types on the ECS keyboard" key:@"keyboard_mode"
                                fallback:0]];
    [form addNote:@"Applies at once. The FujiNet CONFIG ROM has no ECS keyboard support yet, so "
                  @"while this is on only a gamepad or the Controllers window drives its menus."];
    [form beginGroup];
    [self addPads:[self sides] label:@"Plays on" into:form];
    [form addNote:@"Applies at once."];
    [form beginGroup];
    [form addLabel:nil control:[self box:@"Enable gamepads" key:@"enable_gamepad" fallback:1]];
    [form addNote:@"Restarts the session when this window closes."];
    [form beginGroup];
    [self addControlsInto:form];
    return form;
}

/* ---- the others ---------------------------------------------------------- */

- (NSView *)buildFujiNetPane
{
    FujiSettingsForm *form = [self form];
    [self addExternal:@"127.0.0.1:65503" into:form];
    [form addNote:@"Where the other FujiNet listens: its [BOIP] port."];
    [form beginGroup];
    [form addNote:@"These restart the session when this window closes."];
    [form beginGroup];
    [self addWebUIInto:form];
    return form;
}

- (NSView *)buildRomsPane
{
    FujiSettingsForm *form = [self form];
    [self addRoms:&roms path:intvsession_roms_path(_session) into:form];
    return form;
}

- (NSView *)buildPane:(NSString *)name
{
    if ([name isEqual:@"Machine"]) return [self buildMachinePane];
    if ([name isEqual:@"Input"]) return [self buildInputPane];
    if ([name isEqual:@"FujiNet"]) return [self buildFujiNetPane];
    return [self buildRomsPane];
}

- (void)tick
{
    [super tick];
    [self setPlays:[self sides]];
}
@end
