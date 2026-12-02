// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Settings, after qBittorrent's Options dialog (Downloads, Connection, Speed,
// BitTorrent pages). Changes apply at once (Haiku HIG), with Revert and Defaults.
#pragma once

#include "Settings.h"

#include <Messenger.h>
#include <Window.h>

class BButton;
class BCheckBox;
class BFilePanel;
class BMenuField;
class BTextControl;

class SettingsWindow : public BWindow {
public:
	SettingsWindow(BWindow* target, const AppSettings& settings);
	~SettingsWindow() override;
	void MessageReceived(BMessage* message) override;

private:
	void _Show(const AppSettings& settings); // into the controls
	void _Read();                            // from the controls
	void _Send();

	BMessenger fTarget;
	AppSettings fOriginal, fCurrent;
	bool fShowing;

	BTextControl* fSavePath;
	BCheckBox* fShowAddWindow;
	BCheckBox* fStartStopped;
	BTextControl* fPort;
	BCheckBox* fUpnp;
	BTextControl* fMaxConnections;
	BTextControl* fMaxConnectionsTorrent;
	BTextControl* fMaxUploads;
	BTextControl* fMaxUploadsTorrent;
	BTextControl* fDownloadLimit;
	BTextControl* fUploadLimit;
	BCheckBox* fDht;
	BCheckBox* fPex;
	BCheckBox* fLsd;
	BMenuField* fEncryption;
	BButton* fRevert;
	BFilePanel* fPanel;
};
