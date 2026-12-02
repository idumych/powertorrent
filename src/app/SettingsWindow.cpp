// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "SettingsWindow.h"

#include "Messages.h"

#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <FilePanel.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <StringView.h>
#include <TabView.h>
#include <TextControl.h>

#include <cstdlib>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SettingsWindow"

enum { kMsgChanged = 'chng', kMsgRevert = 'rvrt', kMsgDefaults = 'dflt' };


static BTextControl*
NumberField(const char* label)
{
	BTextControl* field = new BTextControl(label, "", new BMessage(kMsgChanged));
	field->SetModificationMessage(new BMessage(kMsgChanged));
	for (uint32 c = 0; c < 256; c++) {
		if (c < '0' || c > '9')
			field->TextView()->DisallowChar(c);
	}
	field->TextView()->SetMaxBytes(9);
	return field;
}


static BCheckBox*
Check(const char* label)
{
	return new BCheckBox(label, new BMessage(kMsgChanged));
}


SettingsWindow::SettingsWindow(BWindow* target, const AppSettings& settings)
	:
	BWindow(BRect(0, 0, 440, 300), B_TRANSLATE("Settings"), B_TITLED_WINDOW,
		B_NOT_ZOOMABLE | B_NOT_RESIZABLE | B_AUTO_UPDATE_SIZE_LIMITS
			| B_CLOSE_ON_ESCAPE),
	fTarget(target),
	fOriginal(settings),
	fCurrent(settings),
	fShowing(false),
	fPanel(NULL)
{
	fSavePath = new BTextControl(B_TRANSLATE("Default save path:"), "",
		new BMessage(kMsgChanged));
	fSavePath->SetModificationMessage(new BMessage(kMsgChanged));
	fShowAddWindow = Check(B_TRANSLATE("Show the add torrent window"));
	fStartStopped = Check(B_TRANSLATE("Do not start the download automatically"));

	fPort = NumberField(B_TRANSLATE("Port used for incoming connections:"));
	fUpnp = Check(B_TRANSLATE("Use UPnP / NAT-PMP port forwarding from my router"));
	fMaxConnections = NumberField(B_TRANSLATE("Global maximum number of connections:"));
	fMaxConnectionsTorrent = NumberField(
		B_TRANSLATE("Maximum number of connections per torrent:"));
	fMaxUploads = NumberField(B_TRANSLATE("Global maximum number of upload slots:"));
	fMaxUploadsTorrent = NumberField(
		B_TRANSLATE("Maximum number of upload slots per torrent:"));

	fDownloadLimit = NumberField(B_TRANSLATE("Download (KiB/s):"));
	fUploadLimit = NumberField(B_TRANSLATE("Upload (KiB/s):"));

	fDht = Check(B_TRANSLATE("Enable DHT (decentralized network) to find more peers"));
	fPex = Check(B_TRANSLATE("Enable Peer Exchange (PeX) to find more peers"));
	fLsd = Check(B_TRANSLATE("Enable Local Peer Discovery to find more peers"));
	BPopUpMenu* encryption = new BPopUpMenu("encryption");
	for (const char* label : {B_TRANSLATE("Allow encryption"),
			B_TRANSLATE("Require encryption"), B_TRANSLATE("Disable encryption")})
		encryption->AddItem(new BMenuItem(label, new BMessage(kMsgChanged)));
	fEncryption = new BMenuField(B_TRANSLATE("Encryption mode:"), encryption);

	BTabView* tabs = new BTabView("tabs", B_WIDTH_FROM_LABEL);
	tabs->SetBorder(B_NO_BORDER);

	BView* downloads = BLayoutBuilder::Group<>(B_VERTICAL)
		.AddGroup(B_HORIZONTAL)
			.Add(fSavePath)
			.Add(new BButton(B_TRANSLATE("Browse" B_UTF8_ELLIPSIS), new BMessage(kMsgBrowse)))
		.End()
		.Add(fShowAddWindow)
		.Add(fStartStopped)
		.AddGlue()
		.SetInsets(B_USE_WINDOW_INSETS)
		.View();
	downloads->SetName(B_TRANSLATE("Downloads"));

	BView* connection = BLayoutBuilder::Grid<>(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
		.AddTextControl(fPort, 0, 0)
		.Add(fUpnp, 0, 1, 2)
		.AddTextControl(fMaxConnections, 0, 2)
		.AddTextControl(fMaxConnectionsTorrent, 0, 3)
		.AddTextControl(fMaxUploads, 0, 4)
		.AddTextControl(fMaxUploadsTorrent, 0, 5)
		.AddGlue(0, 6)
		.SetInsets(B_USE_WINDOW_INSETS)
		.View();
	connection->SetName(B_TRANSLATE("Connection"));

	BView* speed = BLayoutBuilder::Grid<>(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
		.Add(new BStringView("limits", B_TRANSLATE("Global rate limits (0 means unlimited)")),
			0, 0, 2)
		.AddTextControl(fDownloadLimit, 0, 1)
		.AddTextControl(fUploadLimit, 0, 2)
		.AddGlue(0, 3)
		.SetInsets(B_USE_WINDOW_INSETS)
		.View();
	speed->SetName(B_TRANSLATE("Speed"));

	BView* bittorrent = BLayoutBuilder::Group<>(B_VERTICAL)
		.Add(fDht)
		.Add(fPex)
		.Add(new BStringView("pexNote", B_TRANSLATE("(Peer Exchange changes apply after "
			"PowerTorrent is restarted.)")))
		.Add(fLsd)
		.Add(fEncryption)
		.AddGlue()
		.SetInsets(B_USE_WINDOW_INSETS)
		.View();
	bittorrent->SetName(B_TRANSLATE("BitTorrent"));

	tabs->AddTab(downloads);
	tabs->AddTab(connection);
	tabs->AddTab(speed);
	tabs->AddTab(bittorrent);

	fRevert = new BButton(B_TRANSLATE("Revert"), new BMessage(kMsgRevert));
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(tabs)
		.AddGroup(B_HORIZONTAL)
			.Add(new BButton(B_TRANSLATE("Defaults"), new BMessage(kMsgDefaults)))
			.Add(fRevert)
			.AddGlue()
			.SetInsets(B_USE_WINDOW_INSETS)
		.End();

	_Show(fCurrent);
	fRevert->SetEnabled(false);
	CenterIn(target->Frame());
}


SettingsWindow::~SettingsWindow()
{
	delete fPanel;
}


static void
SetNumber(BTextControl* field, int64 value)
{
	BString text;
	text << value;
	if (text != field->Text())
		field->SetText(text.String());
}


void
SettingsWindow::_Show(const AppSettings& s)
{
	fShowing = true;
	if (s.savePath != fSavePath->Text())
		fSavePath->SetText(s.savePath.String());
	fShowAddWindow->SetValue(s.showAddWindow);
	fStartStopped->SetValue(s.startStopped);
	SetNumber(fPort, s.engine.listenPort);
	fUpnp->SetValue(s.engine.upnp);
	SetNumber(fMaxConnections, s.engine.maxConnections);
	SetNumber(fMaxConnectionsTorrent, s.engine.maxConnectionsPerTorrent);
	SetNumber(fMaxUploads, s.engine.maxUploads);
	SetNumber(fMaxUploadsTorrent, s.engine.maxUploadsPerTorrent);
	SetNumber(fDownloadLimit, s.engine.downloadLimit / 1024);
	SetNumber(fUploadLimit, s.engine.uploadLimit / 1024);
	fDht->SetValue(s.engine.dht);
	fPex->SetValue(s.engine.pex);
	fLsd->SetValue(s.engine.lsd);
	BMenuItem* item = fEncryption->Menu()->ItemAt(s.engine.encryption);
	if (item != NULL)
		item->SetMarked(true);
	fShowing = false;
}


void
SettingsWindow::_Read()
{
	AppSettings& s = fCurrent;
	s.savePath = fSavePath->Text();
	s.showAddWindow = fShowAddWindow->Value() == B_CONTROL_ON;
	s.startStopped = fStartStopped->Value() == B_CONTROL_ON;
	int port = atoi(fPort->Text());
	if (port > 0 && port < 65536)
		s.engine.listenPort = port;
	s.engine.upnp = fUpnp->Value() == B_CONTROL_ON;
	// the controls only take digits; empty or 0 falls back to something usable
	auto positive = [](BTextControl* f, int fallback) {
		int value = atoi(f->Text());
		return value > 0 ? value : fallback;
	};
	s.engine.maxConnections = positive(fMaxConnections, 500);
	s.engine.maxConnectionsPerTorrent = positive(fMaxConnectionsTorrent, 100);
	s.engine.maxUploads = positive(fMaxUploads, 20);
	s.engine.maxUploadsPerTorrent = positive(fMaxUploadsTorrent, 4);
	s.engine.downloadLimit = (int64)atoll(fDownloadLimit->Text()) * 1024;
	s.engine.uploadLimit = (int64)atoll(fUploadLimit->Text()) * 1024;
	s.engine.dht = fDht->Value() == B_CONTROL_ON;
	s.engine.pex = fPex->Value() == B_CONTROL_ON;
	s.engine.lsd = fLsd->Value() == B_CONTROL_ON;
	BMenuItem* marked = fEncryption->Menu()->FindMarked();
	s.engine.encryption = marked != NULL ? fEncryption->Menu()->IndexOf(marked) : 0;
}


void
SettingsWindow::_Send()
{
	BMessage message(kMsgSettingsChanged);
	fCurrent.Archive(&message);
	message.what = kMsgSettingsChanged;
	fTarget.SendMessage(&message);
	fRevert->SetEnabled(true);
}


void
SettingsWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgChanged:
			if (fShowing)
				break;
			_Read();
			_Send();
			break;

		case kMsgRevert:
			fCurrent = fOriginal;
			_Show(fCurrent);
			_Send();
			fRevert->SetEnabled(false);
			break;

		case kMsgDefaults:
		{
			AppSettings defaults;
			defaults.engine.listenPort = fCurrent.engine.listenPort; // keep the port
			fCurrent = defaults;
			_Show(fCurrent);
			_Send();
			break;
		}

		case kMsgBrowse:
			if (fPanel == NULL) {
				fPanel = new BFilePanel(B_OPEN_PANEL, new BMessenger(this), NULL,
					B_DIRECTORY_NODE, false, new BMessage(kMsgBrowseDone));
				fPanel->Window()->SetTitle(B_TRANSLATE("Choose a folder"));
			}
			fPanel->SetPanelDirectory(fSavePath->Text());
			fPanel->Show();
			break;

		case kMsgBrowseDone:
		{
			entry_ref ref;
			if (message->FindRef("refs", &ref) == B_OK) {
				fSavePath->SetText(BPath(&ref).Path());
				_Read();
				_Send();
			}
			break;
		}

		default:
			BWindow::MessageReceived(message);
	}
}
