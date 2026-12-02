// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "SearchWindow.h"

#include "AppResources.h"
#include "Columns.h"
#include "Formatting.h"
#include "Messages.h"
#include "Settings.h"
#include "TextFilter.h"

#include <Alert.h>
#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <Clipboard.h>
#include <File.h>
#include <FilePanel.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <SeparatorView.h>
#include <StringView.h>
#include <TabView.h>
#include <TextControl.h>

#include <algorithm>
#include <cctype>
#include <sstream>
#include <thread>
#include <tuple>

#include "AddWindows.h"

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SearchWindow"

enum {
	kMsgPluginsLoaded = 'plld',  // "python", "error", plugins as in ArchivePlugins()
	kMsgStartStop = 'sss!',
	kMsgPoll = 'poll',
	kMsgCategory = 'srct',
	kMsgPluginChoice = 'spch',   // "choice"
	kMsgTabFilter = 'tflt',
	kMsgDownloadResults = 'dres',
	kMsgDescription = 'desc',
	kMsgCopy = 'copy',           // "what": 0 name, 1 download link, 2 description page
	kMsgShowPlugins = 'shpl',
	kMsgCloseTab = 'clst',
	kMsgTabChanged = 'tbch',
	kMsgPluginSetEnabled = 'plen', // "id", "enabled"
	kMsgPluginInstall = 'plin',  // "source"
	kMsgPluginInstallLink = 'plil',
	kMsgPluginUninstall = 'plun', // "id"
	kMsgPluginDone = 'pldn',     // "error"
	kMsgPluginList = 'plls',     // to the plugins window
	kMsgPluginSelection = 'plsl',
	kMsgPluginFromFile = 'plff',
	kMsgPluginFromFileDone = 'plfd',
	kMsgPluginListSite = 'plst',
	kMsgPluginUpdate = 'plup'
};

static const char* kSizeUnits[] = {"B", "KiB", "MiB", "GiB", "TiB"};


static void
ArchivePlugins(BMessage* m, const std::vector<SearchPlugin>& plugins)
{
	for (const SearchPlugin& p : plugins) {
		std::string categories;
		for (const std::string& c : p.categories)
			categories += (categories.empty() ? "" : " ") + c;
		m->AddString("id", p.id.c_str());
		m->AddString("name", p.name.c_str());
		m->AddString("url", p.url.c_str());
		m->AddString("version", p.version.c_str());
		m->AddString("categories", categories.c_str());
	}
}


static std::vector<SearchPlugin>
UnarchivePlugins(const BMessage* m)
{
	std::vector<SearchPlugin> plugins;
	const char* id;
	for (int32 i = 0; m->FindString("id", i, &id) == B_OK; i++) {
		SearchPlugin p;
		p.id = id;
		p.name = m->GetString("name", i, "");
		p.url = m->GetString("url", i, "");
		p.version = m->GetString("version", i, "");
		std::stringstream words(m->GetString("categories", i, ""));
		for (std::string w; words >> w;)
			p.categories.push_back(w);
		plugins.push_back(p);
	}
	return plugins;
}


static std::string
Lower(std::string s)
{
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return tolower(c); });
	return s;
}


static BTextControl*
NumberField(const char* label)
{
	BTextControl* field = new BTextControl(label, "", NULL);
	field->SetModificationMessage(new BMessage(kMsgTabFilter));
	for (uint32 c = 0; c < 256; c++)
		if ((c < '0' || c > '9') && c != '.')
			field->TextView()->DisallowChar(c);
	field->TextView()->SetExplicitMinSize(BSize(be_plain_font->StringWidth("00000"),
		B_SIZE_UNSET));
	return field;
}


static BMenuField*
UnitField(int32 initial)
{
	BPopUpMenu* menu = new BPopUpMenu("unit");
	for (const char* unit : kSizeUnits)
		menu->AddItem(new BMenuItem(unit, new BMessage(kMsgTabFilter)));
	menu->ItemAt(initial)->SetMarked(true);
	return new BMenuField(NULL, menu);
}


// ── one search: its job, its results and their filters ──────────────────────

class SearchTab : public BGroupView {
public:
	SearchTab(SearchWindow* window, const std::string& query, const std::string& category,
		const std::vector<std::string>& plugins);
	bool Poll();                   // true while the search runs
	void Stop() { if (fJob) fJob->Stop(); }
	bool Running() const { return fJob && fJob->Running(); }
	void ApplyFilters();
	std::vector<SearchResult> Selected();
	const std::string& Query() const { return fQuery; }
	KeyedList* List() const { return fList; }

private:
	int64 _Size(BTextControl* field, BMenuField* unit, int64 fallback);
	void _UpdateLabel(size_t shown);

	SearchWindow* fWindow;
	std::string fQuery;
	std::vector<std::string> fWords;
	std::unique_ptr<SearchJob> fJob;
	std::vector<SearchResult> fResults;
	std::string fStatus;
	KeyedList* fList;
	BStringView* fLabel;
	BTextControl* fFilter;
	BMenuField* fSearchIn;
	BTextControl* fMinSeeds;
	BTextControl* fMaxSeeds;
	BTextControl* fMinSize;
	BTextControl* fMaxSize;
	BMenuField* fMinUnit;
	BMenuField* fMaxUnit;
};


SearchTab::SearchTab(SearchWindow* window, const std::string& query,
	const std::string& category, const std::vector<std::string>& plugins)
	:
	BGroupView(B_VERTICAL, B_USE_SMALL_SPACING),
	fWindow(window),
	fQuery(query)
{
	std::stringstream words(Lower(query));
	for (std::string w; words >> w;)
		fWords.push_back(w);
	fJob.reset(new SearchJob(*window->Engine(), plugins, category, query));
	fStatus = fJob->Failed() ? B_TRANSLATE("Search has failed") : B_TRANSLATE("Searching…");

	fList = new KeyedList("results");
	int index = 0;
	for (const auto& [title, width, align] : std::initializer_list<std::tuple<const char*,
			float, alignment>>{{B_TRANSLATE("Name"), 380, B_ALIGN_LEFT},
			{B_TRANSLATE("Size"), 80, B_ALIGN_RIGHT}, {B_TRANSLATE("Seeders"), 70, B_ALIGN_RIGHT},
			{B_TRANSLATE("Leechers"), 70, B_ALIGN_RIGHT}, {B_TRANSLATE("Engine"), 140, B_ALIGN_LEFT},
			{B_TRANSLATE("Published on"), 130, B_ALIGN_LEFT}})
		fList->AddColumn(new ValueColumn(title, width, align), index++);
	fList->SetSortColumn(fList->ColumnAt(2), false, false);
	fList->SetInvocationMessage(new BMessage(kMsgDownloadResults));

	fLabel = new BStringView("label", "");
	fFilter = new BTextControl(B_TRANSLATE("Filter:"), "", NULL);
	fFilter->SetModificationMessage(new BMessage(kMsgTabFilter));
	BPopUpMenu* searchIn = new BPopUpMenu("searchIn");
	searchIn->AddItem(new BMenuItem(B_TRANSLATE("Torrent names only"),
		new BMessage(kMsgTabFilter)));
	searchIn->AddItem(new BMenuItem(B_TRANSLATE("Everywhere"), new BMessage(kMsgTabFilter)));
	searchIn->ItemAt(0)->SetMarked(true);
	fSearchIn = new BMenuField(B_TRANSLATE("Search in:"), searchIn);
	fSearchIn->SetToolTip(B_TRANSLATE("Some search engines also search the torrents' "
		"descriptions. “Torrent names only” shows just the results whose names contain "
		"every word searched for."));
	fMinSeeds = NumberField(B_TRANSLATE("Seeds:"));
	fMaxSeeds = NumberField(B_TRANSLATE("to"));
	fMinSize = NumberField(B_TRANSLATE("Size:"));
	fMaxSize = NumberField(B_TRANSLATE("to"));
	fMinUnit = UnitField(2);
	fMaxUnit = UnitField(3);

	BLayoutBuilder::Group<>(this)
		.AddGroup(B_HORIZONTAL)
			.Add(fLabel)
			.AddGlue()
			.Add(fFilter)
		.End()
		.Add(fList)
		.AddGroup(B_HORIZONTAL)
			.Add(fSearchIn)
			.AddStrut(B_USE_DEFAULT_SPACING)
			.Add(fMinSeeds)
			.Add(fMaxSeeds)
			.AddStrut(B_USE_DEFAULT_SPACING)
			.Add(fMinSize)
			.Add(fMinUnit)
			.Add(fMaxSize)
			.Add(fMaxUnit)
			.AddGlue()
		.End()
		.SetInsets(B_USE_SMALL_INSETS);
	_UpdateLabel(0);
}


bool
SearchTab::Poll()
{
	if (!fJob)
		return false;
	// the reader thread marks the job done only after its last line, so a Take()
	// after seeing that gets everything
	bool done = !fJob->Running();
	std::vector<SearchResult> more = fJob->Take();
	fResults.insert(fResults.end(), more.begin(), more.end());
	bool finishing = done && fStatus == B_TRANSLATE("Searching…");
	if (finishing) {
		fStatus = fJob->Failed() && fResults.empty() ? B_TRANSLATE("Search has failed")
			: fResults.empty() ? B_TRANSLATE("Search returned no results")
			: B_TRANSLATE("Search has finished");
	}
	if (!more.empty() || finishing)
		ApplyFilters();
	return !done;
}


int64
SearchTab::_Size(BTextControl* field, BMenuField* unit, int64 fallback)
{
	if (field->Text()[0] == '\0')
		return fallback;
	BMenuItem* marked = unit->Menu()->FindMarked();
	int32 power = marked != NULL ? unit->Menu()->IndexOf(marked) : 0;
	double value = atof(field->Text());
	for (int32 i = 0; i < power; i++)
		value *= 1024;
	return (int64)value;
}


void
SearchTab::ApplyFilters()
{
	TextFilter filter(fFilter->Text());
	fFilter->MarkAsInvalid(!filter.IsValid());
	bool namesOnly = fSearchIn->Menu()->IndexOf(fSearchIn->Menu()->FindMarked()) == 0;
	int64 minSeeds = fMinSeeds->Text()[0] ? atoll(fMinSeeds->Text()) : 0;
	int64 maxSeeds = fMaxSeeds->Text()[0] ? atoll(fMaxSeeds->Text()) : INT64_MAX;
	int64 minSize = _Size(fMinSize, fMinUnit, 0);
	int64 maxSize = _Size(fMaxSize, fMaxUnit, INT64_MAX);

	std::vector<RowData> rows;
	for (size_t i = 0; i < fResults.size(); i++) {
		const SearchResult& r = fResults[i];
		if (!filter.Matches(r.name))
			continue;
		if (namesOnly) {
			std::string name = Lower(r.name);
			bool all = true;
			for (const std::string& w : fWords)
				all = all && name.find(w) != std::string::npos;
			if (!all)
				continue;
		}
		if ((r.seeds >= 0 && (r.seeds < minSeeds || r.seeds > maxSeeds))
			|| (r.size >= 0 && (r.size < minSize || r.size > maxSize)))
			continue;
		auto count = [](int64 n) { return Cell(n < 0 ? B_TRANSLATE("Unknown")
			: std::to_string(n).c_str(), (double)n); };
		rows.push_back({std::to_string(i), {Cell(r.name.c_str()),
			Cell(FormatSize(r.size), r.size), count(r.seeds), count(r.leechers),
			Cell(fWindow->PluginName(r.engineUrl).c_str()),
			Cell(FormatDate(r.pubDate), r.pubDate)}});
	}
	fList->Sync(rows);
	_UpdateLabel(rows.size());
}


void
SearchTab::_UpdateLabel(size_t shown)
{
	BString text;
	if (shown == fResults.size())
		text.SetToFormat(B_TRANSLATE("Results (%d)"), (int)fResults.size());
	else {
		text.SetToFormat(B_TRANSLATE("Results (showing %d out of %d)"), (int)shown,
			(int)fResults.size());
	}
	text << " – " << fStatus.c_str();
	fLabel->SetText(text.String());
}


std::vector<SearchResult>
SearchTab::Selected()
{
	std::vector<SearchResult> selected;
	for (const std::string& key : fList->SelectedKeys()) {
		size_t index = strtoul(key.c_str(), NULL, 10);
		if (index < fResults.size())
			selected.push_back(fResults[index]);
	}
	return selected;
}


// ── the window ───────────────────────────────────────────────────────────────

SearchWindow::SearchWindow(BWindow* mainWindow)
	:
	BWindow(BRect(0, 0, 900, 520), B_TRANSLATE("Search"), B_DOCUMENT_WINDOW,
		B_AUTO_UPDATE_SIZE_LIMITS),
	fMain(mainWindow),
	fLoading(true),
	fJobs(0),
	fPluginsWindow(NULL),
	fCategoryIndex(0),
	fPluginSelection("enabled"),
	fRunner(NULL)
{
	// no message of its own: it would also fire when focus leaves; Enter presses
	// the default button
	fQuery = new BTextControl("query", NULL, "", NULL);
	BPopUpMenu* categories = new BPopUpMenu("category");
	for (int i = 0; i < kSearchCategoryCount; i++) {
		BMessage* m = new BMessage(kMsgCategory);
		m->AddInt32("index", i);
		categories->AddItem(new BMenuItem(B_TRANSLATE(kSearchCategoryLabels[i]), m));
	}
	fCategory = new BMenuField("category", NULL, categories);
	fPluginChoice = new BMenuField("plugins", NULL, new BPopUpMenu("plugins"));
	fSearchButton = new BButton("search", B_TRANSLATE("Search"), new BMessage(kMsgStartStop));
	if (BBitmap* icon = LoadIcon("tb-search", 16)) {
		fSearchButton->SetIcon(icon);
		delete icon;
	}
	fSearchButton->MakeDefault(true);
	fNotice = new BStringView("notice", B_TRANSLATE("Looking for Python and the search "
		"plugins…"));
	fTabs = new BTabView("tabs", B_WIDTH_FROM_LABEL);
	fTabs->SetExplicitMinSize(BSize(600, 260));
	fDownload = new BButton(B_TRANSLATE("Download"), new BMessage(kMsgDownloadResults));
	fDescription = new BButton(B_TRANSLATE("Open description page"),
		new BMessage(kMsgDescription));
	BPopUpMenu* copy = new BPopUpMenu(B_TRANSLATE("Copy"), false, false);
	for (int what = 0; what < 3; what++) {
		BMessage* m = new BMessage(kMsgCopy);
		m->AddInt32("what", what);
		const char* labels[] = {B_TRANSLATE("Copy name"), B_TRANSLATE("Copy download link"),
			B_TRANSLATE("Copy description page link")};
		copy->AddItem(new BMenuItem(labels[what], m));
	}
	BMenuField* copyField = new BMenuField("copy", NULL, copy);
	copyField->SetExplicitMaxSize(BSize(be_plain_font->StringWidth(B_TRANSLATE("Copy"))
		+ 40, B_SIZE_UNSET));

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.AddGroup(B_HORIZONTAL)
			.Add(fQuery, 3.0f)
			.Add(fCategory)
			.Add(fPluginChoice)
			.Add(fSearchButton)
			.SetInsets(B_USE_WINDOW_INSETS, B_USE_WINDOW_INSETS, B_USE_WINDOW_INSETS,
				B_USE_SMALL_INSETS)
		.End()
		.AddGroup(B_HORIZONTAL)
			.Add(fNotice)
			.AddGlue()
			.SetInsets(B_USE_WINDOW_INSETS, 0, B_USE_WINDOW_INSETS, B_USE_SMALL_INSETS)
		.End()
		.Add(fTabs)
		.AddGroup(B_HORIZONTAL)
			.Add(fDownload)
			.Add(fDescription)
			.Add(copyField)
			.AddGlue()
			.Add(new BButton(B_TRANSLATE("Search plugins…"), new BMessage(kMsgShowPlugins)))
			.SetInsets(B_USE_WINDOW_INSETS, B_USE_SMALL_INSETS, B_USE_WINDOW_INSETS,
				B_USE_WINDOW_INSETS)
		.End();

	AddShortcut('W', B_COMMAND_KEY, new BMessage(kMsgCloseTab));
	if (!_LoadSettings())
		CenterIn(mainWindow->Frame());
	categories->ItemAt(fCategoryIndex)->SetMarked(true);
	_UpdateControls();
	fQuery->MakeFocus(true);

	fEngine.reset(new SearchEngine(NovaDir().String(), ""));
	_ReloadPlugins();
	BMessage poll(kMsgPoll);
	fRunner = new BMessageRunner(BMessenger(this), &poll, 400000);
}


bool
SearchWindow::_LoadSettings()
{
	BFile file((SettingsDir() << "/search").String(), B_READ_ONLY);
	BMessage m;
	if (file.InitCheck() != B_OK || m.Unflatten(&file) != B_OK)
		return false;
	const char* id;
	for (int32 i = 0; m.FindString("disabled", i, &id) == B_OK; i++)
		fDisabled.insert(id);
	fCategoryIndex = std::clamp<int32>(m.GetInt32("category", 0), 0, kSearchCategoryCount - 1);
	fPluginSelection = m.GetString("plugins", "enabled");
	BRect frame = m.GetRect("frame", BRect());
	if (!frame.IsValid())
		return false;
	MoveTo(frame.LeftTop());
	ResizeTo(frame.Width(), frame.Height());
	MoveOnScreen();
	return true;
}


void
SearchWindow::_SaveSettings()
{
	BMessage m;
	for (const std::string& id : fDisabled)
		m.AddString("disabled", id.c_str());
	m.AddInt32("category", fCategoryIndex);
	m.AddString("plugins", fPluginSelection.c_str());
	m.AddRect("frame", Frame());
	BFile file((SettingsDir() << "/search").String(),
		B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	if (file.InitCheck() == B_OK)
		m.Flatten(&file);
}


bool
SearchWindow::QuitRequested()
{
	_SaveSettings();
	delete fRunner;
	fRunner = NULL;
	for (int32 i = 0; i < fTabs->CountTabs(); i++)
		static_cast<SearchTab*>(fTabs->ViewForTab(i))->Stop();
	if (fPluginsWindow != NULL && BMessenger(fPluginsWindow).IsValid()) {
		fPluginsWindow->Lock();
		fPluginsWindow->Quit();
	}
	return true;
}


void
SearchWindow::_ReloadPlugins()
{
	fLoading = true;
	_UpdateControls();
	std::string dir = fEngine->Dir();
	std::string python = fEngine->Python();
	BMessenger target(this);
	std::thread([dir, python, target]() {
		std::string found = python.empty() ? SearchEngine::FindPython() : python;
		SearchEngine engine(dir, found);
		std::string error;
		std::vector<SearchPlugin> plugins = engine.Plugins(&error);
		BMessage loaded(kMsgPluginsLoaded);
		loaded.AddString("python", found.c_str());
		loaded.AddString("error", error.c_str());
		ArchivePlugins(&loaded, plugins);
		target.SendMessage(&loaded);
	}).detach();
}


std::string
SearchWindow::PluginForUrl(const std::string& engineUrl) const
{
	for (const SearchPlugin& p : fPlugins)
		if (p.url == engineUrl)
			return p.id;
	return "";
}


std::string
SearchWindow::PluginName(const std::string& engineUrl) const
{
	for (const SearchPlugin& p : fPlugins)
		if (p.url == engineUrl)
			return p.name;
	return engineUrl;
}


void
SearchWindow::_BuildPluginMenu()
{
	BMenu* menu = fPluginChoice->Menu();
	while (menu->CountItems() > 0)
		delete menu->RemoveItem((int32)0);
	auto add = [menu](const char* label, const std::string& choice) {
		BMessage* m = new BMessage(kMsgPluginChoice);
		m->AddString("choice", choice.c_str());
		menu->AddItem(new BMenuItem(label, m));
	};
	add(B_TRANSLATE("Only enabled"), "enabled");
	add(B_TRANSLATE("All plugins"), "all");
	if (!fPlugins.empty())
		menu->AddSeparatorItem();
	for (const SearchPlugin& p : fPlugins)
		add(p.name.c_str(), p.id);
	bool found = false;
	for (int32 i = 0; i < menu->CountItems(); i++) {
		BMenuItem* item = menu->ItemAt(i);
		if (item->Message() != NULL
			&& fPluginSelection == item->Message()->GetString("choice", "")) {
			item->SetMarked(true);
			found = true;
		}
	}
	if (!found) {
		fPluginSelection = "enabled";
		menu->ItemAt(0)->SetMarked(true);
	}
}


SearchTab*
SearchWindow::_CurrentTab()
{
	if (fTabs->CountTabs() == 0)
		return NULL;
	return static_cast<SearchTab*>(fTabs->ViewForTab(fTabs->Selection()));
}


void
SearchWindow::_UpdateControls()
{
	SearchTab* tab = _CurrentTab();
	bool running = tab != NULL && tab->Running();
	fSearchButton->SetLabel(running ? B_TRANSLATE("Stop") : B_TRANSLATE("Search"));
	bool ready = !fLoading && fEngine && fEngine->Available() && !fPlugins.empty();
	fSearchButton->SetEnabled(running || ready);
	bool selection = tab != NULL && !tab->List()->SelectedKeys().empty();
	fDownload->SetEnabled(selection);
	fDescription->SetEnabled(selection);
}


void
SearchWindow::_StartSearch()
{
	SearchTab* current = _CurrentTab();
	if (current != NULL && current->Running()) {
		current->Stop();
		return;
	}
	std::string query = fQuery->Text();
	query.erase(0, query.find_first_not_of(' '));
	if (query.empty() || !fEngine || !fEngine->Available())
		return;
	std::vector<std::string> plugins;
	for (const SearchPlugin& p : fPlugins) {
		if (fPluginSelection == "all" || fPluginSelection == p.id
			|| (fPluginSelection == "enabled" && fDisabled.count(p.id) == 0))
			plugins.push_back(p.id);
	}
	if (plugins.empty()) {
		BAlert* alert = new BAlert(B_TRANSLATE("Search"), B_TRANSLATE("All search plugins "
			"are disabled. Enable some under “Search plugins…”."), B_TRANSLATE("OK"));
		alert->Go(NULL);
		return;
	}
	SearchTab* tab = new SearchTab(this, query, kSearchCategories[fCategoryIndex], plugins);
	BTab* t = new BTab();
	fTabs->AddTab(tab, t);
	BString label(query.c_str());
	be_plain_font->TruncateString(&label, B_TRUNCATE_END, 160);
	t->SetLabel(label.String());
	fTabs->Select(fTabs->CountTabs() - 1);
	tab->List()->SetSelectionMessage(new BMessage(kMsgTabChanged));
	tab->List()->SetTarget(this);
	_UpdateControls();
}


void
SearchWindow::_SendPluginList()
{
	if (fPluginsWindow == NULL || !BMessenger(fPluginsWindow).IsValid())
		return;
	BMessage list(kMsgPluginList);
	ArchivePlugins(&list, fPlugins);
	for (const SearchPlugin& p : fPlugins)
		list.AddBool("enabled", fDisabled.count(p.id) == 0);
	list.AddBool("loading", fLoading || fJobs > 0);
	BMessenger(fPluginsWindow).SendMessage(&list);
}


void
SearchWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgPluginsLoaded:
		{
			fLoading = false;
			std::string python = message->GetString("python", "");
			fEngine.reset(new SearchEngine(fEngine->Dir(), python));
			fPlugins = UnarchivePlugins(message);
			_BuildPluginMenu();
			if (python.empty()) {
#ifdef __HAIKU__
				fNotice->SetText(B_TRANSLATE("Searching needs Python 3.9 or later: install "
					"it with “pkgman install python3.10” in Terminal."));
#else
				fNotice->SetText(B_TRANSLATE("Searching needs Python 3.9 or later; install "
					"it from your system's packages."));
#endif
			} else if (fPlugins.empty()) {
				fNotice->SetText(B_TRANSLATE("No search plugins are installed. Use "
					"“Search plugins…” to install some."));
			} else {
				BString text;
				text.SetToFormat(B_TRANSLATE("%d search plugins, %d enabled."),
					(int)fPlugins.size(), (int)std::count_if(fPlugins.begin(), fPlugins.end(),
						[this](const SearchPlugin& p) { return fDisabled.count(p.id) == 0; }));
				fNotice->SetText(text.String());
			}
			_UpdateControls();
			_SendPluginList();
			break;
		}

		case kMsgStartStop:
			_StartSearch();
			break;

		case kMsgPoll:
			for (int32 i = 0; i < fTabs->CountTabs(); i++)
				static_cast<SearchTab*>(fTabs->ViewForTab(i))->Poll();
			_UpdateControls();
			break;

		case kMsgCategory:
			fCategoryIndex = message->GetInt32("index", 0);
			break;

		case kMsgPluginChoice:
			fPluginSelection = message->GetString("choice", "enabled");
			break;

		case kMsgTabFilter:
			if (SearchTab* tab = _CurrentTab())
				tab->ApplyFilters();
			break;

		case kMsgTabChanged:
			_UpdateControls();
			break;

		case kMsgDownloadResults:
		{
			SearchTab* tab = _CurrentTab();
			if (tab == NULL)
				break;
			for (const SearchResult& r : tab->Selected()) {
				if (strncasecmp(r.link.c_str(), "magnet:", 7) == 0) {
					// the result's name, so the add window can show it before metadata
					std::string link = r.link;
					if (link.find("&dn=") == std::string::npos
						&& link.find("?dn=") == std::string::npos) {
						link += "&dn=";
						for (unsigned char c : r.name) {
							char hex[4];
							snprintf(hex, sizeof(hex), "%%%02X", c);
							link += isalnum(c) ? std::string(1, (char)c) : std::string(hex);
						}
					}
					BMessage add(kMsgAddSources);
					add.AddString("source", link.c_str());
					fMain.SendMessage(&add);
					continue;
				}
				// the plugin fetches it (nova2dl.py); the main window adds the file
				std::string dir = fEngine->Dir(), python = fEngine->Python();
				std::string plugin = PluginForUrl(r.engineUrl), url = r.link;
				BMessenger target = fMain;
				std::thread([dir, python, plugin, url, target]() {
					std::string error;
					std::string path = SearchEngine(dir, python).Download(plugin, url, &error);
					BMessage done(kMsgDownloaded);
					done.AddString(path.empty() ? "error" : "source",
						path.empty() ? error.c_str() : path.c_str());
					target.SendMessage(&done);
				}).detach();
			}
			break;
		}

		case kMsgDescription:
			if (SearchTab* tab = _CurrentTab()) {
				for (const SearchResult& r : tab->Selected())
					if (!r.descLink.empty())
						OpenUrl(r.descLink.c_str());
			}
			break;

		case kMsgCopy:
		{
			SearchTab* tab = _CurrentTab();
			if (tab == NULL)
				break;
			int32 what = message->GetInt32("what", 0);
			BString text;
			for (const SearchResult& r : tab->Selected()) {
				if (!text.IsEmpty())
					text << "\n";
				text << (what == 0 ? r.name : what == 1 ? r.link : r.descLink).c_str();
			}
			if (text.IsEmpty() || !be_clipboard->Lock())
				break;
			be_clipboard->Clear();
			be_clipboard->Data()->AddData("text/plain", B_MIME_TYPE, text.String(),
				text.Length());
			be_clipboard->Commit();
			be_clipboard->Unlock();
			break;
		}

		case kMsgCloseTab:
		{
			SearchTab* tab = _CurrentTab();
			if (tab == NULL) {
				PostMessage(B_QUIT_REQUESTED);
				break;
			}
			tab->Stop();
			delete fTabs->RemoveTab(fTabs->Selection());
			_UpdateControls();
			break;
		}

		case kMsgShowPlugins:
			if (fPluginsWindow == NULL || !BMessenger(fPluginsWindow).IsValid())
				fPluginsWindow = new PluginsWindow(this);
			fPluginsWindow->Show();
			fPluginsWindow->Activate();
			_ReloadPlugins(); // plugins put in engines/ by hand show up too
			break;

		case kMsgPluginSetEnabled:
		{
			std::string id = message->GetString("id", "");
			if (message->GetBool("enabled", true))
				fDisabled.erase(id);
			else
				fDisabled.insert(id);
			_SaveSettings();
			BMessage again(kMsgPluginsLoaded); // redo the notice and the list
			again.AddString("python", fEngine->Python().c_str());
			ArchivePlugins(&again, fPlugins);
			PostMessage(&again);
			break;
		}

		case kMsgPluginUpdate:
		{
			std::string dir = fEngine->Dir(), python = fEngine->Python();
			BMessenger target(this);
			fJobs++;
			_SendPluginList();
			std::thread([dir, python, target]() {
				std::vector<std::string> changed;
				BMessage done(kMsgPluginDone);
				done.AddString("error",
					SearchEngine(dir, python).Update(kOfficialPlugins, &changed).c_str());
				std::string names;
				for (const std::string& id : changed)
					names += (names.empty() ? "" : ", ") + id;
				done.AddString("info", names.empty()
					? B_TRANSLATE("All your plugins are already up to date.")
					: (B_TRANSLATE("Installed or updated: ") + names + ".").c_str());
				target.SendMessage(&done);
			}).detach();
			break;
		}

		case kMsgPluginInstall:
		case kMsgPluginUninstall:
		{
			bool install = message->what == kMsgPluginInstall;
			std::string arg = message->GetString(install ? "source" : "id", "");
			std::string dir = fEngine->Dir(), python = fEngine->Python();
			BMessenger target(this);
			fJobs++;
			_SendPluginList();
			std::thread([install, arg, dir, python, target]() {
				SearchEngine engine(dir, python);
				BMessage done(kMsgPluginDone);
				done.AddString("error", (install ? engine.Install(arg)
					: engine.Uninstall(arg)).c_str());
				target.SendMessage(&done);
			}).detach();
			break;
		}

		case kMsgPluginDone:
		{
			fJobs--;
			const char* error = message->GetString("error", "");
			if (error[0] != '\0') {
				BAlert* alert = new BAlert(B_TRANSLATE("Search plugins"), error,
					B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
				alert->Go(NULL);
			} else if (message->HasString("info")) {
				BAlert* alert = new BAlert(B_TRANSLATE("Search plugins"),
					message->GetString("info", ""), B_TRANSLATE("OK"));
				alert->Go(NULL);
			}
			_ReloadPlugins();
			break;
		}

		default:
			BWindow::MessageReceived(message);
	}
}


// ── search plugins ───────────────────────────────────────────────────────────

PluginsWindow::PluginsWindow(SearchWindow* owner)
	:
	BWindow(BRect(0, 0, 620, 360), B_TRANSLATE("Search plugins"), B_TITLED_WINDOW,
		B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
	fOwner(owner),
	fBusy(false),
	fPanel(NULL)
{
	fList = new KeyedList("plugins");
	fList->SetSelectionMode(B_SINGLE_SELECTION_LIST);
	int index = 0;
	for (const auto& [title, width] : std::initializer_list<std::pair<const char*, float>>{
			{B_TRANSLATE("Name"), 200}, {B_TRANSLATE("Version"), 60},
			{B_TRANSLATE("URL"), 220}, {B_TRANSLATE("Enabled"), 70}})
		fList->AddColumn(new ValueColumn(title, width), index++);
	fList->SetSelectionMessage(new BMessage(kMsgPluginSelection));
	fList->SetInvocationMessage(new BMessage(kMsgPluginSetEnabled));
	fList->SetExplicitMinSize(BSize(560, 160));

	fInstall = new BButton(B_TRANSLATE("Install from a file…"),
		new BMessage(kMsgPluginFromFile));
	fInstallLink = new BButton(B_TRANSLATE("Install from a link…"),
		new BMessage(kMsgPluginInstallLink));
	fUninstall = new BButton(B_TRANSLATE("Uninstall"), new BMessage(kMsgPluginUninstall));
	fToggle = new BButton(B_TRANSLATE("Disable"), new BMessage(kMsgPluginSetEnabled));
	fStatus = new BStringView("status", "");
	BStringView* warning = new BStringView("warning", B_TRANSLATE("Be sure to comply with "
		"your country's copyright laws when downloading torrents from any of these search "
		"engines."));
	BButton* site = new BButton(B_TRANSLATE("Find plugins on the web"),
		new BMessage(kMsgPluginListSite));
	site->SetToolTip("https://plugins.qbittorrent.org");
	fUpdate = new BButton(B_TRANSLATE("Check for updates"),
		new BMessage(kMsgPluginUpdate));

	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.Add(new BStringView("installed", B_TRANSLATE("Installed search plugins:")))
		.Add(fList)
		.Add(fStatus)
		.AddGroup(B_HORIZONTAL)
			.Add(fToggle)
			.Add(fUninstall)
			.AddGlue()
			.Add(fInstall)
			.Add(fInstallLink)
		.End()
		.Add(new BSeparatorView(B_HORIZONTAL))
		.Add(warning)
		.AddGroup(B_HORIZONTAL)
			.Add(site)
			.AddGlue()
			.Add(fUpdate)
		.End()
		.SetInsets(B_USE_WINDOW_INSETS);
	CenterIn(owner->Frame());
	_UpdateButtons();
}


void
PluginsWindow::_UpdateButtons()
{
	std::vector<std::string> keys = fList->SelectedKeys();
	bool selected = !keys.empty();
	fUninstall->SetEnabled(selected && !fBusy);
	fInstall->SetEnabled(!fBusy);
	fInstallLink->SetEnabled(!fBusy);
	fUpdate->SetEnabled(!fBusy);
	fToggle->SetEnabled(selected);
	fToggle->SetLabel(selected && fEnabled.count(keys[0]) == 0 ? B_TRANSLATE("Enable")
		: B_TRANSLATE("Disable"));
}


void
PluginsWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgPluginList:
		{
			std::vector<SearchPlugin> plugins = UnarchivePlugins(message);
			fEnabled.clear();
			std::vector<RowData> rows;
			for (size_t i = 0; i < plugins.size(); i++) {
				bool enabled = message->GetBool("enabled", i, true);
				if (enabled)
					fEnabled.insert(plugins[i].id);
				rows.push_back({plugins[i].id, {Cell(plugins[i].name.c_str()),
					Cell(plugins[i].version.c_str()), Cell(plugins[i].url.c_str()),
					Cell(enabled ? B_TRANSLATE("Yes") : B_TRANSLATE("No"))}});
			}
			fList->Sync(rows);
			fBusy = message->GetBool("loading", false);
			fStatus->SetText(fBusy ? B_TRANSLATE("Working…")
				: plugins.empty() ? B_TRANSLATE("No plugins are installed yet.") : "");
			_UpdateButtons();
			break;
		}

		case kMsgPluginSelection:
			_UpdateButtons();
			break;

		case kMsgPluginSetEnabled:
		{
			std::vector<std::string> keys = fList->SelectedKeys();
			if (keys.empty())
				break;
			BMessage set(kMsgPluginSetEnabled);
			set.AddString("id", keys[0].c_str());
			set.AddBool("enabled", fEnabled.count(keys[0]) == 0);
			fOwner.SendMessage(&set);
			break;
		}

		case kMsgPluginUninstall:
		{
			std::vector<std::string> keys = fList->SelectedKeys();
			if (keys.empty())
				break;
			BMessage uninstall(kMsgPluginUninstall);
			uninstall.AddString("id", keys[0].c_str());
			fOwner.SendMessage(&uninstall);
			break;
		}

		case kMsgPluginFromFile:
			if (fPanel == NULL) {
				fPanel = new BFilePanel(B_OPEN_PANEL, new BMessenger(this), NULL,
					B_FILE_NODE, false, new BMessage(kMsgPluginFromFileDone));
				fPanel->Window()->SetTitle(B_TRANSLATE("Install search plugin"));
			}
			fPanel->Show();
			break;

		case kMsgPluginFromFileDone:
		{
			entry_ref ref;
			if (message->FindRef("refs", &ref) != B_OK)
				break;
			BMessage install(kMsgPluginInstall);
			install.AddString("source", BPath(&ref).Path());
			fOwner.SendMessage(&install);
			break;
		}

		case kMsgPluginInstallLink:
		{
			BMessage* reply = new BMessage(kMsgPluginInstall);
			(new InputWindow(this, B_TRANSLATE("Install search plugin"),
				B_TRANSLATE("Link:"), B_TRANSLATE("Install"), reply))->Show();
			break;
		}

		case kMsgPluginInstall:  // from the link window: "text"
		{
			BMessage install(kMsgPluginInstall);
			install.AddString("source", message->GetString("text", ""));
			fOwner.SendMessage(&install);
			break;
		}

		case kMsgPluginUpdate:
			fOwner.SendMessage(message);
			break;

		case kMsgPluginListSite:
			OpenUrl("https://plugins.qbittorrent.org");
			break;

		default:
			BWindow::MessageReceived(message);
	}
}
