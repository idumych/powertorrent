// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "AddWindows.h"

#include "Formatting.h"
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
#include <ScrollView.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "AddWindows"

enum { kMsgAdd = 'add!', kMsgCancel = 'cncl', kMsgDownload = 'dwnl' };


AddTorrentWindow::AddTorrentWindow(BWindow* target, const char* source,
	const TorrentPeek& peek, const AppSettings& settings,
	const std::vector<std::string>& categories)
	:
	BWindow(BRect(0, 0, 460, 200), B_TRANSLATE("Add torrent"), B_TITLED_WINDOW,
		B_NOT_ZOOMABLE | B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
	fTarget(target),
	fSource(source),
	fPanel(NULL)
{
	fSavePath = new BTextControl(B_TRANSLATE("Save at:"), settings.savePath, NULL);
	fSavePath->TextView()->SetExplicitMinSize(BSize(280, B_SIZE_UNSET));
	BButton* browse = new BButton(B_TRANSLATE("Browse" B_UTF8_ELLIPSIS),
		new BMessage(kMsgBrowse));

	BPopUpMenu* menu = new BPopUpMenu("category");
	menu->AddItem(new BMenuItem(B_TRANSLATE("Uncategorized"), NULL));
	for (const std::string& name : categories)
		menu->AddItem(new BMenuItem(name.c_str(), NULL));
	menu->ItemAt(0)->SetMarked(true);
	fCategory = new BMenuField(B_TRANSLATE("Category:"), menu);

	fStart = new BCheckBox(B_TRANSLATE("Start torrent"));
	fStart->SetValue(!settings.startStopped);
	fShowAgain = new BCheckBox(B_TRANSLATE("Always show this window when adding torrents"));
	fShowAgain->SetValue(B_CONTROL_ON);

	BString size = peek.size < 0 ? B_TRANSLATE("Not known yet (magnet link)")
		: FormatSize(peek.size).c_str();
	BStringView* name = new BStringView("name", peek.name.c_str());
	name->SetFont(be_bold_font);
	name->SetExplicitMinSize(BSize(300, B_SIZE_UNSET));
	BButton* add = new BButton(B_TRANSLATE("Add"), new BMessage(kMsgAdd));
	add->MakeDefault(true);

	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.Add(name)
		.Add(new BStringView("size", (BString(B_TRANSLATE("Size:")) << " " << size)))
		.AddGrid()
			.AddTextControl(fSavePath, 0, 0)
			.Add(browse, 2, 0)
			.AddMenuField(fCategory, 0, 1)
		.End()
		.Add(fStart)
		.Add(fShowAgain)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(new BButton(B_TRANSLATE("Cancel"), new BMessage(kMsgCancel)))
			.Add(add)
		.End()
		.SetInsets(B_USE_WINDOW_INSETS);
	CenterIn(target->Frame());
}


AddTorrentWindow::~AddTorrentWindow()
{
	delete fPanel;
}


void
AddTorrentWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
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
			if (message->FindRef("refs", &ref) == B_OK)
				fSavePath->SetText(BPath(&ref).Path());
			break;
		}

		case kMsgAdd:
		{
			BMessage add(kMsgAddConfirmed);
			add.AddString("source", fSource);
			add.AddString("save_path", fSavePath->Text());
			BMenuItem* category = fCategory->Menu()->FindMarked();
			int32 index = category != NULL ? fCategory->Menu()->IndexOf(category) : 0;
			add.AddString("category", index > 0 ? category->Label() : "");
			add.AddBool("stopped", fStart->Value() != B_CONTROL_ON);
			if (fShowAgain->Value() != B_CONTROL_ON)
				add.AddBool("show_add_window", false);
			fTarget.SendMessage(&add);
			Quit();
			break;
		}

		case kMsgCancel:
			Quit();
			break;

		default:
			BWindow::MessageReceived(message);
	}
}


void
AddSourceLines(BMessage* sources, const BString& text)
{
	int32 start = 0;
	while (start <= text.Length()) {
		int32 end = text.FindFirst('\n', start);
		if (end < 0)
			end = text.Length();
		BString line;
		text.CopyInto(line, start, end - start);
		line.Trim();
		if (!line.IsEmpty())
			sources->AddString("source", line);
		start = end + 1;
	}
}


AddLinksWindow::AddLinksWindow(BWindow* target)
	:
	BWindow(BRect(0, 0, 480, 260), B_TRANSLATE("Add torrent links"), B_TITLED_WINDOW,
		B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
	fTarget(target)
{
	fLinks = new BTextView("links");
	fLinks->SetStylable(false);
	BScrollView* scroll = new BScrollView("scroll", fLinks, 0, false, true);
	scroll->SetExplicitMinSize(BSize(400, 140));
	BButton* download = new BButton(B_TRANSLATE("Download"), new BMessage(kMsgDownload));
	download->MakeDefault(true);

	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.Add(new BStringView("hint",
			B_TRANSLATE("One link per line (web links, magnet links and info hashes are "
				"supported):")))
		.Add(scroll)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(new BButton(B_TRANSLATE("Cancel"), new BMessage(kMsgCancel)))
			.Add(download)
		.End()
		.SetInsets(B_USE_WINDOW_INSETS);
	CenterIn(target->Frame());
	fLinks->MakeFocus(true);
}


void
AddLinksWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgDownload:
		{
			BMessage sources(kMsgAddSources);
			AddSourceLines(&sources, fLinks->Text());
			if (sources.HasString("source"))
				fTarget.SendMessage(&sources);
			Quit();
			break;
		}

		case kMsgCancel:
			Quit();
			break;

		default:
			BWindow::MessageReceived(message);
	}
}


InputWindow::InputWindow(BWindow* target, const char* title, const char* label,
	const char* button, BMessage* reply)
	:
	BWindow(BRect(0, 0, 320, 80), title, B_TITLED_WINDOW,
		B_NOT_ZOOMABLE | B_NOT_V_RESIZABLE | B_AUTO_UPDATE_SIZE_LIMITS
			| B_CLOSE_ON_ESCAPE),
	fTarget(target),
	fReply(reply)
{
	fText = new BTextControl(label, "", NULL);
	BButton* ok = new BButton(button, new BMessage(kMsgAdd));
	ok->MakeDefault(true);
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.Add(fText)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(new BButton(B_TRANSLATE("Cancel"), new BMessage(kMsgCancel)))
			.Add(ok)
		.End()
		.SetInsets(B_USE_WINDOW_INSETS);
	CenterIn(target->Frame());
	fText->MakeFocus(true);
}


InputWindow::~InputWindow()
{
	delete fReply;
}


void
InputWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgAdd:
			fReply->AddString("text", fText->Text());
			fTarget.SendMessage(fReply);
			Quit();
			break;
		case kMsgCancel:
			Quit();
			break;
		default:
			BWindow::MessageReceived(message);
	}
}
