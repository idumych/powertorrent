// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The transfer list window, after qBittorrent's MainWindow and TransferListWidget:
// a filter sidebar, the torrent list, the detail tabs below it and a status bar.
// It owns the Engine; every engine call happens on this window's thread.
#pragma once

#include "Engine.h"
#include "Settings.h"
#include "TextFilter.h"

#include <Window.h>

#include <map>
#include <memory>
#include <string>

class BFilePanel;
class BListView;
class BMenu;
class BMenuField;
class BMenuItem;
class BMessageRunner;
class BPopUpMenu;
class BStringView;
class BTextControl;
class BView;
class DetailsView;
class KeyedList;
class SettingsWindow;

class MainWindow : public BWindow {
public:
	MainWindow();
	~MainWindow() override;
	bool QuitRequested() override;
	void MessageReceived(BMessage* message) override;
	void DispatchMessage(BMessage* message, BHandler* target) override;

private:
	BMenu* _BuildMenus();
	BView* _BuildToolbar();
	void _Refresh();
	void _UpdateSidebar();
	void _UpdateTitle(const SessionStats& stats);
	void _AddSources(BMessage* message);
	void _UpdateTextFilter();
	void _ConfirmRemove();
	void _ShowContextMenu(BPoint screenWhere);
	BMenu* _CategoryMenu();
	void _ApplySettings(const AppSettings& settings);
	std::vector<std::string> _Selected();

	AppSettings fSettings;
	std::unique_ptr<Engine> fEngine;
	std::vector<TorrentInfo> fTorrents;

	KeyedList* fList;
	BListView* fStatusList;
	BListView* fCategoryList;
	BView* fSidebar;
	DetailsView* fDetails;
	BView* fStatusBar;
	BStringView* fDhtView;
	BStringView* fDownView;
	BStringView* fUpView;
	BMenuItem* fSidebarItem;
	BMenuItem* fStatusBarItem;
	BMenuItem* fSpeedInTitleItem;
	BMenuItem* fDeskbarItem;
	BTextControl* fFilterField;
	BMenuField* fFilterBy;
	TextFilter fTextFilter;
	BWindow* fSearchWindow;
	std::vector<std::string> fTempFiles;     // downloaded .torrent files to delete
	BMessageRunner* fRunner;
	BFilePanel* fOpenPanel;
	BWindow* fLinksWindow;
	SettingsWindow* fSettingsWindow;
	std::vector<std::string> fCategoryNames; // fCategoryList rows after the first two
};
