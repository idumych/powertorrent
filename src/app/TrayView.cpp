// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "TrayView.h"

#include "Messages.h"

#include <AppFileInfo.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <Deskbar.h>
#include <File.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <Roster.h>
#include <Window.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "TrayView"

enum { kMsgTrayShow = 'tshw', kMsgTrayQuit = 'tqut', kMsgTrayRemove = 'trmv' };


PowerTorrentTrayView::PowerTorrentTrayView(float size)
	:
	BView(BRect(0, 0, size - 1, size - 1), TRAY_ITEM_NAME, B_FOLLOW_NONE,
		B_WILL_DRAW),
	fIcon(NULL)
{
}


PowerTorrentTrayView::PowerTorrentTrayView(BMessage* archive)
	:
	BView(archive),
	fIcon(NULL)
{
}


PowerTorrentTrayView::~PowerTorrentTrayView()
{
	delete fIcon;
}


BArchivable*
PowerTorrentTrayView::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, "PowerTorrentTrayView"))
		return NULL;
	return new PowerTorrentTrayView(archive);
}


status_t
PowerTorrentTrayView::Archive(BMessage* into, bool deep) const
{
	status_t status = BView::Archive(into, deep);
	if (status == B_OK)
		status = into->AddString("add_on", APP_SIGNATURE);
	if (status == B_OK)
		status = into->AddString("class", "PowerTorrentTrayView");
	return status;
}


void
PowerTorrentTrayView::AttachedToWindow()
{
	BView::AttachedToWindow();
	AdoptParentColors();
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	entry_ref ref;
	if (fIcon == NULL && be_roster->FindApp(APP_SIGNATURE, &ref) == B_OK) {
		BFile file(&ref, B_READ_ONLY);
		BAppFileInfo info(&file);
		fIcon = new BBitmap(Bounds(), B_RGBA32);
		if (info.GetIcon(fIcon, (icon_size)(Bounds().IntegerWidth() + 1)) != B_OK) {
			delete fIcon;
			fIcon = NULL;
		}
	}
	SetToolTip("PowerTorrent");
}


void
PowerTorrentTrayView::Draw(BRect)
{
	if (fIcon != NULL)
		DrawBitmap(fIcon, B_ORIGIN);
}


void
PowerTorrentTrayView::MouseDown(BPoint where)
{
	int32 buttons = 0;
	Window()->CurrentMessage()->FindInt32("buttons", &buttons);
	if ((buttons & B_SECONDARY_MOUSE_BUTTON) == 0) {
		BMessage show(kMsgShowWindow);
		be_roster->Launch(APP_SIGNATURE, &show); // starts the app if it isn't running
		return;
	}
	BPopUpMenu* menu = new BPopUpMenu("tray", false, false);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Show PowerTorrent"), new BMessage(kMsgTrayShow)));
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(B_TRANSLATE("Remove from Deskbar"),
		new BMessage(kMsgTrayRemove)));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Quit"), new BMessage(kMsgTrayQuit)));
	menu->SetTargetForItems(this);
	menu->SetAsyncAutoDestruct(true);
	menu->Go(ConvertToScreen(where), true, false, true);
}


void
PowerTorrentTrayView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgTrayShow:
		{
			BMessage show(kMsgShowWindow);
			be_roster->Launch(APP_SIGNATURE, &show);
			break;
		}
		case kMsgTrayQuit:
			BMessenger(APP_SIGNATURE).SendMessage(B_QUIT_REQUESTED);
			break;
		case kMsgTrayRemove:
			// tell the app, so its setting follows; then go
			BMessenger(APP_SIGNATURE).SendMessage(kMsgTrayRemoved);
			BDeskbar().RemoveItem(TRAY_ITEM_NAME);
			break;
		default:
			BView::MessageReceived(message);
	}
}


void
ShowInDeskbar(bool show)
{
	BDeskbar deskbar;
	if (!deskbar.IsRunning())
		return;
	bool shown = deskbar.HasItem(TRAY_ITEM_NAME);
	if (show && !shown) {
		float size = deskbar.MaxItemHeight();
		PowerTorrentTrayView view(size >= 16 ? size : 16);
		deskbar.AddItem(&view);
	} else if (!show && shown)
		deskbar.RemoveItem(TRAY_ITEM_NAME);
}
