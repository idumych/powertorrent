// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Deskbar tray item: the app's icon; a click shows the window, the secondary
// button offers a menu. It lives in the Deskbar (on Linux, Hokku's tray bridge),
// which loads it from the app by its archive's "add_on" signature.
#pragma once

#include <View.h>

#define TRAY_ITEM_NAME "PowerTorrentTray"

class BBitmap;

class _EXPORT PowerTorrentTrayView : public BView {
public:
	PowerTorrentTrayView(float size);
	PowerTorrentTrayView(BMessage* archive);
	~PowerTorrentTrayView() override;
	static BArchivable* Instantiate(BMessage* archive);
	status_t Archive(BMessage* into, bool deep = true) const override;

	void AttachedToWindow() override;
	void Draw(BRect updateRect) override;
	void MouseDown(BPoint where) override;
	void MessageReceived(BMessage* message) override;

private:
	BBitmap* fIcon;
};

// add or remove the item; does nothing where there is no Deskbar
void ShowInDeskbar(bool show);
