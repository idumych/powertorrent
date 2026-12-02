// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// What the app keeps in its resources: toolbar icons, and qBittorrent's nova3
// search scripts, which are written out to the settings folder to be run.
#pragma once

#include <String.h>

class BBitmap;

// a vector icon from the app's resources ("tb-start"), size × size; NULL if missing
BBitmap* LoadIcon(const char* name, float size);

// B_USER_SETTINGS_DIRECTORY/PowerTorrent/nova3, brought up to date with the
// scripts in the app's resources (plugins in engines/ are left alone)
BString NovaDir();

// opens an http(s) link in the web browser
void OpenUrl(const char* url);
