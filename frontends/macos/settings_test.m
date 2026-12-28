/*
 * settings_test: every pane of the Settings window is laid out cleanly; what applies
 * at once does; changes that wait for the window restart once when it closes;
 * and the controls still work when it is opened again.
 *
 * Copyright (C) 2026 Thomas Cherryhomes
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#import "SettingsWindow.h"
#import "settings/SettingsChecks.h"

#include <string.h>

static void test(BOOL window, NSString *config, NSString *data, NSString *folder)
{
    intvsession_paths paths;
    memset(&paths, 0, sizeof paths);
    paths.config_dir = config.fileSystemRepresentation;
    paths.data_dir = data.fileSystemRepresentation;
    intvsession *session = intvsession_new(&paths);
    check(session != NULL, @"a session");
    if (!session) return;

    __block int restarts = 0, opened = 0;
    IntvSettingsWindow *settings = [[IntvSettingsWindow alloc] initWithSession:session];
    settings.onRestart = ^{ restarts++; };
    settings.onControls = ^(BOOL open) { opened += open; };

    __block int imports = 0;
    settings.onImport = ^(BOOL folder) { imports += folder ? 10 : 1; };
    __block int keyboards = 0;
    settings.onKeyboard = ^{ keyboards++; };
    checkPanes(settings, window, folder, @"intv");
    if (window) {
        [settings showPane:@"Input"];
        check(toggle(settings.pane, @"The keyboard types on the ECS keyboard") && keyboards == 1 &&
              intvsession_get_int(session, "keyboard_mode", 0) == 1, @"the ECS keyboard applies at once");
        [settings showPane:@"ROMs"];
        check(shows(settings.pane, @"Not imported"), @"a missing ROM says so");
        check(toggle(settings.pane, @"Import\u2026") &&
              toggle(settings.pane, @"Import a Folder\u2026") && imports == 11, @"both Import buttons ask");
        [settings.window close];
        check(restarts == 0, @"what applies at once restarts nothing");

        [settings showPane:@"FujiNet"];
        check(toggle(settings.pane, @"Use external FujiNet") && restarts == 0,
              @"nothing restarts while the window is open");
        [settings.window close];
        check(restarts == 1, @"closing restarts once");
        [settings showPane:@"Input"];
        check(toggle(settings.pane, @"Open Controllers") && opened == 1,
              @"the Input pane works after the window was closed");
        [settings.window close];
        check(restarts == 1, @"closing with nothing to apply restarts nothing");
    }
    intvsession_free(session);
}

int main(int argc, const char *argv[])
{
    return settingsTestMain(argc, argv, test);
}
