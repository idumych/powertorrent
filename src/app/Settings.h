// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The app's settings: a flattened BMessage in
// B_USER_SETTINGS_DIRECTORY/PowerTorrent/settings (Haiku HIG).
#pragma once

#include "Engine.h"

#include <Message.h>
#include <Rect.h>
#include <String.h>

#include <vector>

struct AppSettings {
	EngineSettings engine;
	BString savePath;
	bool showAddWindow = true;
	bool startStopped = false;
	bool showSidebar = true;
	bool showStatusBar = true;
	bool speedInTitle = false;
	bool showInDeskbar = true;
	int32 filterBy = 0;            // 0 name, 1 save path
	bool filterRegex = false;
	BRect frame;                   // invalid = first run, centre it
	BMessage columns;              // BColumnListView::SaveState()
	std::vector<BString> categories;

	AppSettings();                 // defaults
	void Archive(BMessage* into) const;
	void Unarchive(const BMessage* from);
};

BString SettingsDir();             // created if missing
BString StateDir();                // the torrents' resume data
void LoadSettings(AppSettings& settings);
void SaveSettings(const AppSettings& settings);
