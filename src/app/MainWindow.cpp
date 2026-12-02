// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "MainWindow.h"

#include "AddWindows.h"
#include "Columns.h"
#include "DetailsView.h"
#include "Formatting.h"
#include "Messages.h"
#include "SettingsWindow.h"
#include "AppResources.h"
#include "Search.h"
#include "SearchWindow.h"
#include "TrayView.h"

#include <Alert.h>
#include <Application.h>
#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <Entry.h>
#include <FilePanel.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <Notification.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Roster.h>
#include <Screen.h>
#include <ScrollView.h>
#include <SeparatorView.h>
#include <TextControl.h>
#include <TextView.h>
#include <SplitView.h>
#include <StringView.h>

#include <algorithm>
#include <thread>
#include <set>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MainWindow"

enum {
	kColName, kColSize, kColProgress, kColStatus, kColSeeds, kColPeers, kColDown,
	kColUp, kColEta, kColRatio, kColCategory, kColAdded, kColCompleted, kColTracker,
	kColDownloaded, kColUploaded, kColRemaining, kColActive, kColSavePath,
	kColAvailability
};


// a section heading in the sidebar: bold, and not a filter
class HeadingItem : public BStringItem {
public:
	HeadingItem(const char* text) : BStringItem(text) { SetEnabled(false); }
	void DrawItem(BView* owner, BRect frame, bool complete) override
	{
		owner->SetLowColor(owner->ViewColor());
		owner->FillRect(frame, B_SOLID_LOW);
		owner->SetFont(be_bold_font);
		owner->SetHighColor(ui_color(B_LIST_ITEM_TEXT_COLOR));
		font_height height;
		owner->GetFontHeight(&height);
		owner->DrawString(Text(), BPoint(frame.left + 4, frame.bottom - height.descent - 2));
		owner->SetFont(be_plain_font);
	}
};


static void
SetShown(BView* view, bool shown)
{
	if (shown && view->IsHidden())
		view->Show();
	else if (!shown && !view->IsHidden())
		view->Hide();
}


static void
SetItemText(BListView* list, int32 index, const BString& text)
{
	BStringItem* item = static_cast<BStringItem*>(list->ItemAt(index));
	if (item != NULL && text != item->Text()) {
		item->SetText(text.String());
		list->InvalidateItem(index);
	}
}


MainWindow::MainWindow()
	:
	BWindow(BRect(100, 100, 1160, 720), "PowerTorrent", B_DOCUMENT_WINDOW,
		B_AUTO_UPDATE_SIZE_LIMITS),
	fRunner(NULL),
	fOpenPanel(NULL),
	fLinksWindow(NULL),
	fSettingsWindow(NULL)
{
	fSearchWindow = NULL;
	LoadSettings(fSettings);
	create_directory(fSettings.savePath.String(), 0755);
	fEngine.reset(new Engine(StateDir().String(), fSettings.engine));

	// the torrent list
	fList = new KeyedList("torrents");
	struct { const char* title; float width; alignment align; bool visible; } columns[] = {
		{B_TRANSLATE("Name"), 220, B_ALIGN_LEFT, true},
		{B_TRANSLATE("Size"), 80, B_ALIGN_RIGHT, true},
		{B_TRANSLATE("Progress"), 100, B_ALIGN_CENTER, true},
		{B_TRANSLATE("Status"), 100, B_ALIGN_LEFT, true},
		{B_TRANSLATE("Seeds"), 70, B_ALIGN_RIGHT, true},
		{B_TRANSLATE("Peers"), 70, B_ALIGN_RIGHT, true},
		{B_TRANSLATE("Down speed"), 90, B_ALIGN_RIGHT, true},
		{B_TRANSLATE("Up speed"), 90, B_ALIGN_RIGHT, true},
		{B_TRANSLATE("ETA"), 70, B_ALIGN_RIGHT, true},
		{B_TRANSLATE("Ratio"), 60, B_ALIGN_RIGHT, true},
		{B_TRANSLATE("Category"), 90, B_ALIGN_LEFT, true},
		{B_TRANSLATE("Added on"), 130, B_ALIGN_LEFT, true},
		{B_TRANSLATE("Completed on"), 130, B_ALIGN_LEFT, false},
		{B_TRANSLATE("Tracker"), 160, B_ALIGN_LEFT, false},
		{B_TRANSLATE("Downloaded"), 90, B_ALIGN_RIGHT, false},
		{B_TRANSLATE("Uploaded"), 90, B_ALIGN_RIGHT, false},
		{B_TRANSLATE("Remaining"), 90, B_ALIGN_RIGHT, false},
		{B_TRANSLATE("Time active"), 90, B_ALIGN_RIGHT, false},
		{B_TRANSLATE("Save path"), 180, B_ALIGN_LEFT, false},
		{B_TRANSLATE("Availability"), 80, B_ALIGN_RIGHT, false},
	};
	int index = 0;
	for (const auto& c : columns) {
		BColumn* column = index == kColProgress
			? new ProgressColumn(c.title, c.width)
			: new ValueColumn(c.title, c.width, c.align);
		column->SetVisible(c.visible);
		fList->AddColumn(column, index++);
	}
	fList->SetSortColumn(fList->ColumnAt(kColAdded), false, true);
	fList->SetSelectionMessage(new BMessage(kMsgSelectionChanged));
	fList->SetInvocationMessage(new BMessage(kMsgOpenFolder));
	if (!fSettings.columns.IsEmpty())
		fList->LoadState(&fSettings.columns);

	// the filter sidebar: status and categories, each with its own selection
	fStatusList = new BListView("status");
	for (int f = 0; f < kFilterCount; f++)
		fStatusList->AddItem(new BStringItem(FilterLabel((StatusFilter)f)));
	fStatusList->Select(0);
	fStatusList->SetSelectionMessage(new BMessage(kMsgFilterChanged));
	fCategoryList = new BListView("categories");
	fCategoryList->AddItem(new BStringItem(B_TRANSLATE("All")));
	fCategoryList->AddItem(new BStringItem(B_TRANSLATE("Uncategorized")));
	fCategoryList->Select(0);
	fCategoryList->SetSelectionMessage(new BMessage(kMsgFilterChanged));
	// tall enough for every status, wide enough for the longest with a count
	BListItem* first = fStatusList->ItemAt(0);
	first->Update(fStatusList, be_plain_font);
	float listHeight = first->Height() * kFilterCount + 2;
	float listWidth = be_plain_font->StringWidth(FilterLabel(kFilterStalledDownloading))
		+ be_plain_font->StringWidth(" (000)") + 12;
	fStatusList->SetExplicitMinSize(BSize(listWidth, listHeight));
	fStatusList->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, listHeight));

	fSidebar = BLayoutBuilder::Group<>(B_VERTICAL, 0)
		.Add(new BStringView("statusHeading", B_TRANSLATE("Status")))
		.Add(fStatusList)
		.AddStrut(B_USE_HALF_ITEM_SPACING)
		.Add(new BStringView("categoryHeading", B_TRANSLATE("Categories")))
		.Add(new BScrollView("categoryScroll", fCategoryList, 0, false, true,
			B_NO_BORDER))
		.SetInsets(B_USE_HALF_ITEM_INSETS)
		.View();
	for (const char* name : {"statusHeading", "categoryHeading"})
		static_cast<BStringView*>(fSidebar->FindView(name))->SetFont(be_bold_font);

	fDetails = new DetailsView(this);

	fDhtView = new BStringView("dht", "");
	fDownView = new BStringView("down", "");
	fUpView = new BStringView("up", "");
	fStatusBar = BLayoutBuilder::Group<>(B_HORIZONTAL, B_USE_DEFAULT_SPACING)
		.AddGlue()
		.Add(fDhtView)
		.Add(fDownView)
		.Add(fUpView)
		// clear of the document window's resize corner
		.SetInsets(B_USE_HALF_ITEM_INSETS, 2, B_V_SCROLL_BAR_WIDTH + 4, 2)
		.View();

	BSplitView* right = new BSplitView(B_VERTICAL, B_USE_HALF_ITEM_SPACING);
	BLayoutBuilder::Split<>(right).Add(fList, 0.6f).Add(fDetails, 0.4f);
	BSplitView* main = new BSplitView(B_HORIZONTAL, B_USE_HALF_ITEM_SPACING);
	BLayoutBuilder::Split<>(main).Add(fSidebar, 0.15f).Add(right, 0.85f);

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(_BuildMenus())
		.Add(_BuildToolbar())
		.Add(new BSeparatorView(B_HORIZONTAL))
		.Add(main)
		.Add(fStatusBar);

	_UpdateTextFilter();
	SetShown(fSidebar, fSettings.showSidebar);
	SetShown(fStatusBar, fSettings.showStatusBar);
	if (fSettings.frame.IsValid()) {
		MoveTo(fSettings.frame.LeftTop());
		ResizeTo(fSettings.frame.Width(), fSettings.frame.Height());
		MoveOnScreen();
	} else {
		BRect screen = BScreen(this).Frame();
		ResizeTo(std::min(Frame().Width(), screen.Width() - 40),
			std::min(Frame().Height(), screen.Height() - 60));
		CenterOnScreen();
	}

#ifndef APP_VOS
	ShowInDeskbar(fSettings.showInDeskbar);
#endif
	_Refresh();
	BMessage refresh(kMsgRefresh);
	fRunner = new BMessageRunner(BMessenger(this), &refresh, 1000000);
}


MainWindow::~MainWindow()
{
	delete fRunner;
	delete fOpenPanel;
}


BMenu*
MainWindow::_BuildMenus()
{
	BMenuBar* bar = new BMenuBar("menu");
	BLayoutBuilder::Menu<>(bar)
		.AddMenu(B_TRANSLATE("File"))
			.AddItem(B_TRANSLATE("Add torrent file" B_UTF8_ELLIPSIS), kMsgOpenTorrent, 'O')
			.AddItem(B_TRANSLATE("Add torrent link" B_UTF8_ELLIPSIS), kMsgOpenLinks, 'O',
				B_SHIFT_KEY)
			.AddSeparator()
			.AddItem(B_TRANSLATE("Settings" B_UTF8_ELLIPSIS), kMsgSettings, ',')
			.AddItem(B_TRANSLATE("About PowerTorrent" B_UTF8_ELLIPSIS), B_ABOUT_REQUESTED)
			.AddSeparator()
			.AddItem(B_TRANSLATE("Quit"), B_QUIT_REQUESTED, 'Q')
		.End()
		.AddMenu(B_TRANSLATE("Edit"))
			.AddItem(B_TRANSLATE("Start"), kMsgStart, 'S', B_SHIFT_KEY)
			.AddItem(B_TRANSLATE("Stop"), kMsgStop, 'P')
			.AddItem(B_TRANSLATE("Remove" B_UTF8_ELLIPSIS), kMsgRemove)
			.AddSeparator()
			.AddItem(B_TRANSLATE("Start all"), kMsgStartAll)
			.AddItem(B_TRANSLATE("Stop all"), kMsgStopAll)
			.AddSeparator()
			.AddItem(B_TRANSLATE("Force recheck"), kMsgRecheck)
			.AddItem(B_TRANSLATE("Open destination folder"), kMsgOpenFolder)
			.AddSeparator()
			.AddItem(B_TRANSLATE("Select all"), B_SELECT_ALL, 'A')
			.AddItem(B_TRANSLATE("Filter torrents"), kMsgFocusFilter, 'F')
		.End()
		.AddMenu(B_TRANSLATE("View"))
			.AddItem(B_TRANSLATE("Filters sidebar"), kMsgToggleSidebar)
			.AddItem(B_TRANSLATE("Status bar"), kMsgToggleStatusBar)
			.AddItem(B_TRANSLATE("Speed in title bar"), kMsgToggleSpeedInTitle)
			.AddSeparator()
			.AddItem(B_TRANSLATE("Show in Deskbar"), kMsgToggleDeskbar)
		.End()
		.AddMenu(B_TRANSLATE("Tools"))
			.AddItem(B_TRANSLATE("Search" B_UTF8_ELLIPSIS), kMsgSearch, 'F', B_SHIFT_KEY)
		.End()
		.AddMenu(B_TRANSLATE("Help"))
			.AddItem(B_TRANSLATE("PowerTorrent website"), kMsgWebsite)
		.End();
	BMenu* view = bar->SubmenuAt(2);
	fSidebarItem = view->ItemAt(0);
	fStatusBarItem = view->ItemAt(1);
	fSpeedInTitleItem = view->ItemAt(2);
	fSidebarItem->SetMarked(fSettings.showSidebar);
	fStatusBarItem->SetMarked(fSettings.showStatusBar);
	fSpeedInTitleItem->SetMarked(fSettings.speedInTitle);
	fDeskbarItem = view->ItemAt(4);
	fDeskbarItem->SetMarked(fSettings.showInDeskbar);
#ifdef APP_VOS
	// shortcut: V\OS's Deskbar can't load add-ons from an executable; a tray item
	// there needs its own add-on library (references/vitruvianos.md)
	fDeskbarItem->SetEnabled(false);
#endif
	bar->FindItem(B_ABOUT_REQUESTED)->SetTarget(be_app);
	bar->FindItem(B_SELECT_ALL)->SetTarget(this);
	return bar;
}


BView*
MainWindow::_BuildToolbar()
{
	// qBittorrent's toolbar: an icon beside each label, then the filter box
	struct { const char* label; const char* icon; uint32 what; const char* tip; } buttons[] = {
		{B_TRANSLATE("Add file"), "tb-add-file", kMsgOpenTorrent,
			B_TRANSLATE("Add a torrent file")},
		{B_TRANSLATE("Add link"), "tb-add-link", kMsgOpenLinks,
			B_TRANSLATE("Add magnet links or links to torrent files")},
		{B_TRANSLATE("Remove"), "tb-remove", kMsgRemove,
			B_TRANSLATE("Remove the selected torrents")},
		{NULL, NULL, 0, NULL},
		{B_TRANSLATE("Start"), "tb-start", kMsgStart, B_TRANSLATE("Start the selected torrents")},
		{B_TRANSLATE("Stop"), "tb-stop", kMsgStop, B_TRANSLATE("Stop the selected torrents")},
		{NULL, NULL, 0, NULL},
		{B_TRANSLATE("Open folder"), "tb-folder", kMsgOpenFolder,
			B_TRANSLATE("Open the folder of the selected torrent")},
		{B_TRANSLATE("Search"), "tb-search", kMsgSearch,
			B_TRANSLATE("Search for torrents with search plugins")},
		{B_TRANSLATE("Settings"), "tb-settings", kMsgSettings, NULL},
	};
	font_height fh;
	be_plain_font->GetHeight(&fh);
	float iconSize = roundf((fh.ascent + fh.descent) * 1.6f);

	BGroupView* toolbar = new BGroupView(B_HORIZONTAL, 0);
	BGroupLayout* layout = toolbar->GroupLayout();
	layout->SetInsets(B_USE_HALF_ITEM_INSETS, 3, B_USE_WINDOW_INSETS, 3);
	for (const auto& b : buttons) {
		if (b.label == NULL) {
			BSeparatorView* separator = new BSeparatorView(B_VERTICAL);
			separator->SetExplicitMaxSize(BSize(B_SIZE_UNSET, iconSize + 6));
			layout->AddView(separator);
			continue;
		}
		BButton* button = new BButton(b.label, b.label, new BMessage(b.what));
		button->SetFlat(true);
		if (BBitmap* icon = LoadIcon(b.icon, iconSize)) {
			button->SetIcon(icon);
			delete icon;
		}
		if (b.tip != NULL)
			button->SetToolTip(b.tip);
		layout->AddView(button);
	}
	layout->AddItem(BSpaceLayoutItem::CreateGlue());

	fFilterField = new BTextControl("filter", B_TRANSLATE("Filter:"), "",
		new BMessage(kMsgFilterText));
	fFilterField->SetModificationMessage(new BMessage(kMsgFilterText));
	// narrow enough that the window fits a 1024 × 768 screen
	fFilterField->TextView()->SetExplicitMinSize(BSize(be_plain_font->StringWidth("m") * 7,
		B_SIZE_UNSET));
	// no tooltip on text fields: it covers what's typed, and on Linux (Hokku) a
	// tooltip shown while typing took the keyboard focus
	BPopUpMenu* by = new BPopUpMenu("by", false, false);
	BMessage* name = new BMessage(kMsgFilterBy);
	name->AddInt32("by", 0);
	BMessage* path = new BMessage(kMsgFilterBy);
	path->AddInt32("by", 1);
	by->AddItem(new BMenuItem(B_TRANSLATE("Name"), name));
	by->AddItem(new BMenuItem(B_TRANSLATE("Save path"), path));
	by->AddSeparatorItem();
	by->AddItem(new BMenuItem(B_TRANSLATE("Use regular expressions"),
		new BMessage(kMsgFilterRegex)));
	fFilterBy = new BMenuField("filterBy", NULL, by);
	layout->AddView(fFilterField);
	layout->AddView(fFilterBy);
	return toolbar;
}


void
MainWindow::_UpdateTextFilter()
{
	BMenu* menu = fFilterBy->Menu();
	for (int32 i = 0; i < 2; i++)
		menu->ItemAt(i)->SetMarked(i == fSettings.filterBy);
	menu->ItemAt(3)->SetMarked(fSettings.filterRegex);
	fFilterBy->MenuItem()->SetLabel(menu->ItemAt(fSettings.filterBy)->Label());
	fTextFilter = TextFilter(fFilterField->Text(), fSettings.filterRegex);
	fFilterField->MarkAsInvalid(!fTextFilter.IsValid());
}


bool
MainWindow::QuitRequested()
{
	fSettings.frame = Frame();
	fSettings.columns.MakeEmpty();
	fList->SaveState(&fSettings.columns);
	SaveSettings(fSettings);
	delete fRunner;
	fRunner = NULL;
	fEngine.reset(); // saves every torrent's resume data
	for (const std::string& temp : fTempFiles)
		::remove(temp.c_str());
	if (fSearchWindow != NULL && BMessenger(fSearchWindow).IsValid()) {
		fSearchWindow->Lock();
		fSearchWindow->Quit();
	}
	be_app->PostMessage(B_QUIT_REQUESTED);
	return true;
}


std::vector<std::string>
MainWindow::_Selected()
{
	return fList->SelectedKeys();
}


void
MainWindow::DispatchMessage(BMessage* message, BHandler* target)
{
	if (message->what == B_KEY_DOWN && target == fList->ScrollView()) {
		const char* bytes = message->GetString("bytes", "");
		if (bytes[0] == B_DELETE) {
			_ConfirmRemove();
			return;
		}
	}
	BWindow::DispatchMessage(message, target);
	if (message->what == B_MOUSE_DOWN)
		fDetails->HandleMouseDown(message, target);
	if (message->what == B_MOUSE_DOWN && target == fList->ScrollView()
		&& (message->GetInt32("buttons", 0) & B_SECONDARY_MOUSE_BUTTON) != 0) {
		BPoint where = message->GetPoint("be:view_where", BPoint());
		fList->ScrollView()->ConvertToScreen(&where);
		_ShowContextMenu(where);
	}
}


void
MainWindow::_ShowContextMenu(BPoint where)
{
	if (_Selected().empty())
		return;
	BPopUpMenu* menu = new BPopUpMenu("torrent", false, false);
	BLayoutBuilder::Menu<>(menu)
		.AddItem(B_TRANSLATE("Start"), kMsgStart)
		.AddItem(B_TRANSLATE("Stop"), kMsgStop)
		.AddItem(B_TRANSLATE("Remove" B_UTF8_ELLIPSIS), kMsgRemove)
		.AddSeparator()
		.AddItem(B_TRANSLATE("Open destination folder"), kMsgOpenFolder)
		.AddItem(B_TRANSLATE("Force recheck"), kMsgRecheck);
	menu->AddSeparatorItem();
	menu->AddItem(_CategoryMenu());
	menu->SetTargetForItems(this);
	menu->SetAsyncAutoDestruct(true);
	menu->Go(where, true, false, true);
}


BMenu*
MainWindow::_CategoryMenu()
{
	BMenu* menu = new BMenu(B_TRANSLATE("Category"));
	BMessage* reset = new BMessage(kMsgSetCategory);
	reset->AddString("category", "");
	menu->AddItem(new BMenuItem(B_TRANSLATE("Uncategorized"), reset));
	menu->AddSeparatorItem();
	for (const std::string& name : fCategoryNames) {
		BMessage* set = new BMessage(kMsgSetCategory);
		set->AddString("category", name.c_str());
		menu->AddItem(new BMenuItem(name.c_str(), set));
	}
	if (!fCategoryNames.empty())
		menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(B_TRANSLATE("New category" B_UTF8_ELLIPSIS),
		new BMessage(kMsgNewCategory)));
	menu->SetTargetForItems(this);
	return menu;
}


void
MainWindow::_Refresh()
{
	for (const EngineEvent& event : fEngine->Pump()) {
		BNotification notification(event.type == EngineEvent::kError
			? B_ERROR_NOTIFICATION : B_INFORMATION_NOTIFICATION);
		notification.SetGroup("PowerTorrent");
		if (event.type == EngineEvent::kFinished) {
			notification.SetTitle(B_TRANSLATE("Download completed"));
			BString text(B_TRANSLATE("“%name%” has finished downloading."));
			text.ReplaceAll("%name%", event.name.c_str());
			notification.SetContent(text);
		} else if (event.type == EngineEvent::kError) {
			notification.SetTitle(B_TRANSLATE("Torrent error"));
			notification.SetContent((event.name + ": " + event.message).c_str());
		} else
			continue;
		notification.Send();
	}

	fTorrents = fEngine->Torrents();
	StatusFilter filter = (StatusFilter)std::max<int32>(0, fStatusList->CurrentSelection());
	int32 categoryIndex = std::max<int32>(0, fCategoryList->CurrentSelection());

	std::vector<RowData> rows;
	for (const TorrentInfo& t : fTorrents) {
		if (!MatchesFilter(filter, t.state, t.uploadRate))
			continue;
		if (!fTextFilter.Matches(fSettings.filterBy == 1 ? t.savePath : t.name))
			continue;
		if (categoryIndex == 1 && !t.category.empty())
			continue;
		if (categoryIndex >= 2 && (size_t)categoryIndex - 2 < fCategoryNames.size()
			&& t.category != fCategoryNames[categoryIndex - 2])
			continue;
		char seeds[48], peers[48];
		snprintf(seeds, sizeof(seeds), "%d (%d)", t.seeds, std::max(t.seedsTotal, 0));
		snprintf(peers, sizeof(peers), "%d (%d)", t.peers, std::max(t.peersTotal, 0));
		char availability[32] = "";  // stays empty for a seed: libtorrent gives -1
		if (t.availability >= 0)
			snprintf(availability, sizeof(availability), "%.3f", t.availability);
		RowData row;
		row.key = t.id;
		row.cells = {
			Cell(t.name.c_str()),
			Cell(FormatSize(t.size), t.size),
			Cell(FormatProgress(t.progress), t.progress),
			Cell(t.error.empty() ? B_TRANSLATE(StateLabel(t.state)) : t.error.c_str(),
				(double)t.state),
			Cell(seeds, t.seeds),
			Cell(peers, t.peers),
			Cell(t.downloadRate > 0 ? FormatSpeed(t.downloadRate) : "", t.downloadRate),
			Cell(t.uploadRate > 0 ? FormatSpeed(t.uploadRate) : "", t.uploadRate),
			Cell(FormatDuration(t.eta), t.eta < 0 ? 1e18 : t.eta),
			Cell(FormatRatio(t.ratio), t.ratio),
			Cell(t.category.c_str()),
			Cell(FormatDate(t.addedOn), t.addedOn),
			Cell(FormatDate(t.completedOn), t.completedOn),
			Cell(t.tracker.c_str()),
			Cell(FormatSize(t.downloaded), t.downloaded),
			Cell(FormatSize(t.uploaded), t.uploaded),
			Cell(FormatSize(t.size - t.done), t.size - t.done),
			Cell(FormatDuration(t.activeTime), t.activeTime),
			Cell(t.savePath.c_str()),
			Cell(availability, t.availability),
		};
		rows.push_back(row);
	}
	fList->Sync(rows);
	_UpdateSidebar();

	std::vector<std::string> selected = _Selected();
	const TorrentInfo* current = NULL;
	if (selected.size() == 1) {
		for (const TorrentInfo& t : fTorrents)
			if (t.id == selected[0])
				current = &t;
	}
	fDetails->Update(*fEngine, current);

	SessionStats stats = fEngine->Stats();
	BString dht;
	dht.SetToFormat(B_TRANSLATE("DHT: %d nodes"), stats.dhtNodes);
	fDhtView->SetText(fSettings.engine.dht ? dht.String() : "");
	// as qBittorrent's status bar: speed [limit] (session total)
	auto speed = [](const char* arrow, int64_t rate, int64_t limit, int64_t total) {
		std::string text = arrow + FormatSpeed(rate);
		if (limit > 0)
			text += " [" + FormatSpeed(limit) + "]";
		return text + " (" + FormatSize(total) + ")";
	};
	fDownView->SetText(speed("↓ ", stats.downloadRate, fSettings.engine.downloadLimit,
		stats.downloadedSession).c_str());
	fUpView->SetText(speed("↑ ", stats.uploadRate, fSettings.engine.uploadLimit,
		stats.uploadedSession).c_str());
	_UpdateTitle(stats);
}


void
MainWindow::_UpdateSidebar()
{
	int counts[kFilterCount] = {};
	std::map<std::string, int> perCategory;
	int uncategorized = 0;
	for (const TorrentInfo& t : fTorrents) {
		for (int f = 0; f < kFilterCount; f++)
			counts[f] += MatchesFilter((StatusFilter)f, t.state, t.uploadRate);
		if (t.category.empty())
			uncategorized++;
		else
			perCategory[t.category]++;
	}
	for (int f = 0; f < kFilterCount; f++) {
		BString text;
		text << B_TRANSLATE(FilterLabel((StatusFilter)f)) << " (" << counts[f] << ")";
		SetItemText(fStatusList, f, text);
	}

	// categories: the saved ones, plus any a torrent has
	std::set<std::string> names;
	for (const BString& name : fSettings.categories)
		names.insert(name.String());
	for (const auto& [name, count] : perCategory)
		names.insert(name);
	std::vector<std::string> sorted(names.begin(), names.end());
	if (sorted != fCategoryNames) {
		std::string selected;
		int32 index = fCategoryList->CurrentSelection();
		if (index >= 2)
			selected = fCategoryNames[index - 2];
		while (fCategoryList->CountItems() > 2)
			delete fCategoryList->RemoveItem(2);
		fCategoryNames = sorted;
		for (const std::string& name : fCategoryNames)
			fCategoryList->AddItem(new BStringItem(name.c_str()));
		if (!selected.empty()) {
			auto it = std::find(fCategoryNames.begin(), fCategoryNames.end(), selected);
			fCategoryList->Select(it == fCategoryNames.end() ? 0
				: 2 + (it - fCategoryNames.begin()));
		}
	}
	BString text;
	text << B_TRANSLATE("All") << " (" << (int)fTorrents.size() << ")";
	SetItemText(fCategoryList, 0, text);
	text = "";
	text << B_TRANSLATE("Uncategorized") << " (" << uncategorized << ")";
	SetItemText(fCategoryList, 1, text);
	for (size_t i = 0; i < fCategoryNames.size(); i++) {
		text = "";
		text << fCategoryNames[i].c_str() << " (" << perCategory[fCategoryNames[i]] << ")";
		SetItemText(fCategoryList, 2 + i, text);
	}
}


void
MainWindow::_UpdateTitle(const SessionStats& stats)
{
	BString title("PowerTorrent");
	if (fSettings.speedInTitle) {
		title.SetToFormat("[D: %s, U: %s] PowerTorrent",
			FormatSpeed(stats.downloadRate).c_str(), FormatSpeed(stats.uploadRate).c_str());
	}
	if (title != Title())
		SetTitle(title.String());
}


void
MainWindow::_AddSources(BMessage* message)
{
	const char* source;
	for (int32 i = 0; message->FindString("source", i, &source) == B_OK; i++) {
		if (strncmp(source, "http://", 7) == 0 || strncmp(source, "https://", 8) == 0) {
			// fetched by nova3's helpers.download_file, on a thread of its own
			std::string url = source, dir = NovaDir().String();
			BMessenger target(this);
			std::thread([url, dir, target]() {
				std::string error;
				std::string path = SearchEngine(dir).Download("", url, &error);
				BMessage done(kMsgDownloaded);
				done.AddString(path.empty() ? "error" : "source",
					path.empty() ? error.c_str() : path.c_str());
				target.SendMessage(&done);
			}).detach();
			continue;
		}
		TorrentPeek peek = PeekTorrent(source);
		if (!peek.error.empty()) {
			BAlert* alert = new BAlert(B_TRANSLATE("Add torrent"), peek.error.c_str(),
				B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
			alert->Go(NULL);
			continue;
		}
		if (fSettings.showAddWindow) {
			(new AddTorrentWindow(this, source, peek, fSettings, fCategoryNames))->Show();
			continue;
		}
		BMessage add(kMsgAddConfirmed);
		add.AddString("source", source);
		add.AddString("save_path", fSettings.savePath);
		add.AddBool("stopped", fSettings.startStopped);
		PostMessage(&add);
	}
}


void
MainWindow::_ConfirmRemove()
{
	std::vector<std::string> ids = _Selected();
	if (ids.empty())
		return;
	BString text;
	if (ids.size() == 1) {
		std::string name;
		for (const TorrentInfo& t : fTorrents)
			if (t.id == ids[0])
				name = t.name;
		text = B_TRANSLATE("Remove “%name%” from the transfer list?");
		text.ReplaceAll("%name%", name.c_str());
	} else {
		text.SetToFormat(B_TRANSLATE("Remove these %d torrents from the transfer list?"),
			(int)ids.size());
	}
	BAlert* alert = new BAlert(B_TRANSLATE("Remove torrent"), text.String(),
		B_TRANSLATE("Cancel"), B_TRANSLATE("Remove and delete files"),
		B_TRANSLATE("Remove"), B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	BMessage* reply = new BMessage(kMsgRemoveConfirmed);
	for (const std::string& id : ids)
		reply->AddString("id", id.c_str());
	alert->Go(new BInvoker(reply, this));
}


void
MainWindow::_ApplySettings(const AppSettings& incoming)
{
	fSettings.engine = incoming.engine;
	fSettings.savePath = incoming.savePath;
	fSettings.showAddWindow = incoming.showAddWindow;
	fSettings.startStopped = incoming.startStopped;
	fEngine->Apply(fSettings.engine);
	SaveSettings(fSettings);
}


void
MainWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgRefresh:
			_Refresh();
			break;

		case kMsgSelectionChanged:
		case kMsgFilterChanged:
			if (fStatusList->CurrentSelection() < 0)
				fStatusList->Select(0);
			if (fCategoryList->CurrentSelection() < 0)
				fCategoryList->Select(0);
			_Refresh();
			break;

		case kMsgOpenTorrent:
			if (fOpenPanel == NULL) {
				fOpenPanel = new BFilePanel(B_OPEN_PANEL, new BMessenger(this), NULL,
					B_FILE_NODE, true);
				fOpenPanel->Window()->SetTitle(B_TRANSLATE("Add torrent file"));
			}
			fOpenPanel->Show();
			break;

		case B_REFS_RECEIVED:
		case B_SIMPLE_DATA:
		{
			BMessage sources(kMsgAddSources);
			entry_ref ref;
			for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++)
				sources.AddString("source", BPath(&ref).Path());
			const char* text;
			ssize_t size;
			if (message->FindData("text/plain", B_MIME_TYPE, (const void**)&text,
					&size) == B_OK) {
				sources.AddString("source", BString(text, size));
			}
			_AddSources(&sources);
			break;
		}

		case kMsgOpenLinks:
			if (fLinksWindow == NULL || !BMessenger(fLinksWindow).IsValid())
				fLinksWindow = new AddLinksWindow(this);
			fLinksWindow->Show();
			fLinksWindow->Activate();
			break;

		case kMsgAddSources:
			_AddSources(message);
			break;

		case kMsgDownloaded:
			if (message->HasString("source")) {
				fTempFiles.push_back(message->GetString("source", ""));
				_AddSources(message);
			} else {
				BAlert* alert = new BAlert(B_TRANSLATE("Add torrent"),
					message->GetString("error", ""), B_TRANSLATE("OK"), NULL, NULL,
					B_WIDTH_AS_USUAL, B_WARNING_ALERT);
				alert->Go(NULL);
			}
			break;

		case kMsgAddConfirmed:
		{
			std::string category = message->GetString("category", "");
			std::string error = fEngine->Add(message->GetString("source", ""),
				message->GetString("save_path", fSettings.savePath.String()), category,
				message->GetBool("stopped", false));
			if (!error.empty()) {
				BAlert* alert = new BAlert(B_TRANSLATE("Add torrent"), error.c_str(),
					B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
				alert->Go(NULL);
			}
			// a downloaded .torrent is read now (its info goes into the resume data)
			auto temp = std::find(fTempFiles.begin(), fTempFiles.end(),
				message->GetString("source", ""));
			if (temp != fTempFiles.end()) {
				::remove(temp->c_str());
				fTempFiles.erase(temp);
			}
			if (message->HasBool("show_add_window")) {
				fSettings.showAddWindow = message->GetBool("show_add_window", true);
				SaveSettings(fSettings);
			}
			_Refresh();
			break;
		}

		case kMsgStart:
		case kMsgStop:
		case kMsgRecheck:
			for (const std::string& id : _Selected()) {
				if (message->what == kMsgStart)
					fEngine->Start(id);
				else if (message->what == kMsgStop)
					fEngine->Stop(id);
				else
					fEngine->Recheck(id);
			}
			_Refresh();
			break;

		case kMsgStartAll:
		case kMsgStopAll:
			for (const TorrentInfo& t : fTorrents) {
				if (message->what == kMsgStartAll)
					fEngine->Start(t.id);
				else
					fEngine->Stop(t.id);
			}
			_Refresh();
			break;

		case kMsgRemove:
			_ConfirmRemove();
			break;

		case B_SELECT_ALL:
			// in a text field it selects the text
			if (BTextView* text = dynamic_cast<BTextView*>(CurrentFocus())) {
				text->SelectAll();
				break;
			}
			for (int32 i = 0; i < fList->CountRows(); i++)
				fList->AddToSelection(fList->RowAt(i));
			_Refresh();
			break;

		case kMsgRemoveConfirmed:
		{
			int32 which = message->GetInt32("which", 0);
			if (which == 0)
				break;
			const char* id;
			for (int32 i = 0; message->FindString("id", i, &id) == B_OK; i++)
				fEngine->Remove(id, which == 1);
			_Refresh();
			break;
		}

		case kMsgOpenFolder:
			for (const std::string& id : _Selected()) {
				for (const TorrentInfo& t : fTorrents) {
					if (t.id != id)
						continue;
					// a folder torrent's own folder, else the one it was saved in
					BEntry entry((t.savePath + "/" + t.name).c_str());
					if (!entry.IsDirectory())
						entry.SetTo(t.savePath.c_str());
					entry_ref ref;
					if (entry.GetRef(&ref) == B_OK)
						be_roster->Launch(&ref);
				}
			}
			break;

		case kMsgSetCategory:
		{
			const char* category = message->GetString("category", "");
			for (const std::string& id : _Selected())
				fEngine->SetCategory(id, category);
			_Refresh();
			break;
		}

		case kMsgNewCategory:
			(new InputWindow(this, B_TRANSLATE("New category"),
				B_TRANSLATE("Category:"), B_TRANSLATE("Add"),
				new BMessage(kMsgNewCategoryName)))->Show();
			break;

		case kMsgNewCategoryName:
		{
			BString name = message->GetString("text", "");
			name.Trim();
			if (name.IsEmpty())
				break;
			if (std::find(fSettings.categories.begin(), fSettings.categories.end(), name)
					== fSettings.categories.end()) {
				fSettings.categories.push_back(name);
				SaveSettings(fSettings);
			}
			for (const std::string& id : _Selected())
				fEngine->SetCategory(id, name.String());
			_Refresh();
			break;
		}

		case kMsgFilePriority:
		{
			const char* id = message->GetString("id", "");
			int32 priority = message->GetInt32("priority", kPriorityNormal);
			int32 file;
			for (int32 i = 0; message->FindInt32("file", i, &file) == B_OK; i++)
				fEngine->SetFilePriority(id, file, priority);
			_Refresh();
			break;
		}

		case kMsgSettings:
			if (fSettingsWindow == NULL || !BMessenger(fSettingsWindow).IsValid())
				fSettingsWindow = new SettingsWindow(this, fSettings);
			fSettingsWindow->Show();
			fSettingsWindow->Activate();
			break;

		case kMsgSettingsChanged:
		{
			AppSettings incoming;
			incoming.Unarchive(message);
			_ApplySettings(incoming);
			_Refresh();
			break;
		}

		case kMsgToggleSidebar:
			fSettings.showSidebar = !fSettings.showSidebar;
			fSidebarItem->SetMarked(fSettings.showSidebar);
			SetShown(fSidebar, fSettings.showSidebar);
			break;

		case kMsgToggleStatusBar:
			fSettings.showStatusBar = !fSettings.showStatusBar;
			fStatusBarItem->SetMarked(fSettings.showStatusBar);
			SetShown(fStatusBar, fSettings.showStatusBar);
			break;

		case kMsgToggleSpeedInTitle:
			fSettings.speedInTitle = !fSettings.speedInTitle;
			fSpeedInTitleItem->SetMarked(fSettings.speedInTitle);
			_UpdateTitle(fEngine->Stats());
			break;

		case kMsgToggleDeskbar:
		case kMsgTrayRemoved:
			fSettings.showInDeskbar = message->what == kMsgToggleDeskbar
				? !fSettings.showInDeskbar : false;
			fDeskbarItem->SetMarked(fSettings.showInDeskbar);
#ifndef APP_VOS
			if (message->what == kMsgToggleDeskbar)
				ShowInDeskbar(fSettings.showInDeskbar);
#endif
			SaveSettings(fSettings);
			break;

		case kMsgFilterText:
			_UpdateTextFilter();
			_Refresh();
			break;

		case kMsgFilterBy:
			fSettings.filterBy = message->GetInt32("by", 0);
			_UpdateTextFilter();
			_Refresh();
			break;

		case kMsgFilterRegex:
			fSettings.filterRegex = !fSettings.filterRegex;
			_UpdateTextFilter();
			_Refresh();
			break;

		case kMsgFocusFilter:
			fFilterField->MakeFocus(true);
			fFilterField->TextView()->SelectAll();
			break;

		case kMsgSearch:
			if (fSearchWindow == NULL || !BMessenger(fSearchWindow).IsValid())
				fSearchWindow = new SearchWindow(this);
			fSearchWindow->Show();
			fSearchWindow->Activate();
			break;

		case kMsgWebsite:
		{
			const char* argv[] = {"https://github.com/idumych/powertorrent", NULL};
			be_roster->Launch("application/x-vnd.Be.URL.https", 1, argv);
			break;
		}

		case kMsgShowWindow:
			if (IsHidden())
				Show();
			if (IsMinimized())
				Minimize(false);
			Activate();
			break;

		default:
			BWindow::MessageReceived(message);
	}
}
