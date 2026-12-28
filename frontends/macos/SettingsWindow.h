/*
 * IntvSettingsWindow -- the Settings window: Machine, Input, FujiNet and ROMs.
 * See SettingsWindow.m, and settings/ for what every machine shares.
 *
 * Copyright (C) 2026 Thomas Cherryhomes
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#import "settings/SettingsPanes.h"

#include "intvsession.h"

@interface IntvSettingsWindow : FujiSettingsPanes
- (instancetype)initWithSession:(intvsession *)session;

/* The keyboard moved to the ECS keyboard, or back. */
@property (nonatomic, copy) void (^onKeyboard)(void);
@end
