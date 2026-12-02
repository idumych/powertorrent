// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Searching with plugins, after qBittorrent's SearchWidget, SearchJobWidget and
// PluginSelectDialog: a query, a category and the plugins to ask; each search gets
// a tab of results that can be filtered and downloaded. Python runs only on
// threads of its own, never on a window's thread.
#pragma once

#include "Search.h"

#include <Messenger.h>
#include <Window.h>

#include <memory>
#include <set>
#include <string>
#include <vector>

class BButton;
class BFilePanel;
class KeyedList;
class BMenuField;
class BStringView;
class BTabView;
class BTextControl;
class PluginsWindow;
class SearchTab;

class SearchWindow : public BWindow {
public:
	SearchWindow(BWindow* mainWindow);
	bool QuitRequested() override;
	void MessageReceived(BMessage* message) override;

	const std::vector<SearchPlugin>& Plugins() const { return fPlugins; }
	std::string PluginForUrl(const std::string& engineUrl) const;
	std::string PluginName(const std::string& engineUrl) const;
	const SearchEngine* Engine() const { return fEngine.get(); }
	BMessenger MainWindow() const { return fMain; }

private:
	bool _LoadSettings();               // false on the first run
	void _SaveSettings();
	void _ReloadPlugins();             // on a thread; kMsgPluginsLoaded comes back
	void _BuildPluginMenu();
	void _StartSearch();
	void _UpdateControls();
	void _SendPluginList();
	SearchTab* _CurrentTab();

	BMessenger fMain;
	std::unique_ptr<SearchEngine> fEngine;
	std::vector<SearchPlugin> fPlugins;
	std::set<std::string> fDisabled;
	bool fLoading;
	int32 fJobs;                       // installs, uninstalls, updates running

	BTextControl* fQuery;
	BMenuField* fCategory;
	BMenuField* fPluginChoice;
	BButton* fSearchButton;
	BStringView* fNotice;
	BTabView* fTabs;
	BButton* fDownload;
	BButton* fDescription;
	PluginsWindow* fPluginsWindow;
	int32 fCategoryIndex;
	std::string fPluginSelection;      // "enabled", "all" or a plugin id
	BMessageRunner* fRunner;
};

class PluginsWindow : public BWindow {
public:
	PluginsWindow(SearchWindow* owner);
	void MessageReceived(BMessage* message) override;

private:
	void _UpdateButtons();

	BMessenger fOwner;
	KeyedList* fList;
	BButton* fUninstall;
	BButton* fInstall;
	BButton* fInstallLink;
	BButton* fUpdate;
	bool fBusy;
	BButton* fToggle;
	BStringView* fStatus;
	BFilePanel* fPanel;
	std::set<std::string> fEnabled;
};
