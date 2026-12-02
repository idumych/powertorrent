// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Small windows that ask for input: adding a torrent (after qBittorrent's
// AddNewTorrentDialog), adding links (DownloadFromURLDialog), and one text field.
#pragma once

#include "Engine.h"
#include "Settings.h"

#include <Messenger.h>
#include <Window.h>

#include <string>
#include <vector>

// each non-empty line of text as a "source" (links, magnet links, info hashes)
void AddSourceLines(BMessage* sources, const BString& text);


class BCheckBox;
class BFilePanel;
class BMenuField;
class BTextControl;
class BTextView;

class AddTorrentWindow : public BWindow {
public:
	AddTorrentWindow(BWindow* target, const char* source, const TorrentPeek& peek,
		const AppSettings& settings, const std::vector<std::string>& categories);
	~AddTorrentWindow() override;
	void MessageReceived(BMessage* message) override;

private:
	BMessenger fTarget;
	BString fSource;
	BTextControl* fSavePath;
	BMenuField* fCategory;
	BCheckBox* fStart;
	BCheckBox* fShowAgain;
	BFilePanel* fPanel;
};

class AddLinksWindow : public BWindow {
public:
	AddLinksWindow(BWindow* target);
	void MessageReceived(BMessage* message) override;

private:
	BMessenger fTarget;
	BTextView* fLinks;
};

class InputWindow : public BWindow {
public:
	// sends `reply` with a "text" string to target
	InputWindow(BWindow* target, const char* title, const char* label,
		const char* button, BMessage* reply);
	~InputWindow() override;
	void MessageReceived(BMessage* message) override;

private:
	BMessenger fTarget;
	BMessage* fReply;
	BTextControl* fText;
};
