// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "DetailsView.h"

#include "Columns.h"
#include "Formatting.h"
#include "Messages.h"

#include <Box.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <ScrollView.h>
#include <StringView.h>

#include <algorithm>
#include <cstdio>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DetailsView"

enum { kTabGeneral, kTabTrackers, kTabPeers, kTabWebSeeds, kTabContent };


static rgb_color
Mix(rgb_color a, rgb_color b, float ratio) // ratio 0 = a, 1 = b
{
	auto channel = [ratio](uint8 x, uint8 y) { return (uint8)(x + (y - x) * ratio + 0.5f); };
	return make_color(channel(a.red, b.red), channel(a.green, b.green),
		channel(a.blue, b.blue));
}


// qBittorrent's DownloadedPiecesBar and PieceAvailabilityBar: a piece's value
// (0…1, how much it has or how available it is) shades it from the background
// to the bar colour; pieces being downloaded mix in green
class PiecesBar : public BView {
public:
	PiecesBar(const char* name)
		:
		BView(name, B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE)
	{
		font_height height;
		be_plain_font->GetHeight(&height);
		float h = ceilf(height.ascent + height.descent);
		SetExplicitMinSize(BSize(100, h));
		SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, h));
	}

	void SetPieces(const std::vector<float>& values, const std::vector<float>& downloading)
	{
		if (values == fValues && downloading == fDownloading)
			return;
		fValues = values;
		fDownloading = downloading;
		Invalidate();
	}

	void Draw(BRect) override
	{
		BRect bounds = Bounds();
		SetHighColor(tint_color(ui_color(B_PANEL_BACKGROUND_COLOR), B_DARKEN_2_TINT));
		StrokeRect(bounds);
		bounds.InsetBy(1, 1);
		int width = bounds.IntegerWidth() + 1;
		std::vector<float> values = ScalePieces(fValues, width);
		std::vector<float> downloading = ScalePieces(fDownloading, width);
		rgb_color background = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
		rgb_color piece = ui_color(B_STATUS_BAR_COLOR);
		rgb_color active = Mix(piece, make_color(0, 255, 0), 0.5f);
		BeginLineArray(width);
		for (int x = 0; x < width; x++) {
			// the share of the pixel's pieces that it has, and that are on their way
			float have = values[x], loading = downloading.empty() ? 0 : downloading[x];
			rgb_color color = Mix(background, piece, have + loading);
			if (loading > 0)
				color = Mix(color, active, loading / (have + loading));
			AddLine(BPoint(bounds.left + x, bounds.top),
				BPoint(bounds.left + x, bounds.bottom), color);
		}
		EndLineArray();
	}

private:
	std::vector<float> fValues, fDownloading;
};


static KeyedList*
MakeList(const char* name, std::initializer_list<std::pair<const char*, float>> columns,
	int progressColumn = -1)
{
	KeyedList* list = new KeyedList(name);
	int index = 0;
	for (const auto& [title, width] : columns) {
		BColumn* column = index == progressColumn
			? (BColumn*)new ProgressColumn(title, width)
			: (BColumn*)new ValueColumn(title, width);
		list->AddColumn(column, index++);
	}
	return list;
}


static BTab*
AddLabeledTab(BTabView* tabs, BView* view, const char* label)
{
	BTab* tab = new BTab();
	tabs->AddTab(view, tab);
	tab->SetLabel(label);
	return tab;
}


static const char*
PriorityLabel(int priority)
{
	if (priority == kPriorityIgnore)
		return B_TRANSLATE("Do not download");
	if (priority >= kPriorityMaximum)
		return B_TRANSLATE("Maximum");
	if (priority > kPriorityNormal)
		return B_TRANSLATE("High");
	return B_TRANSLATE("Normal");
}


DetailsView::DetailsView(BHandler* target)
	:
	BTabView("details", B_WIDTH_FROM_LABEL),
	fTarget(target)
{
	fTrackers = MakeList("trackers", {{B_TRANSLATE("URL"), 260}, {B_TRANSLATE("Tier"), 40},
		{B_TRANSLATE("Status"), 100}, {B_TRANSLATE("Seeds"), 60},
		{B_TRANSLATE("Leeches"), 60}, {B_TRANSLATE("Times downloaded"), 110},
		{B_TRANSLATE("Message"), 200}});
	fPeers = MakeList("peers", {{B_TRANSLATE("IP/Address"), 150},
		{B_TRANSLATE("Client"), 140}, {B_TRANSLATE("Connection"), 80},
		{B_TRANSLATE("Flags"), 70}, {B_TRANSLATE("Progress"), 80},
		{B_TRANSLATE("Down speed"), 90}, {B_TRANSLATE("Up speed"), 90},
		{B_TRANSLATE("Downloaded"), 90}, {B_TRANSLATE("Uploaded"), 90}}, 4);
	fWebSeeds = new BListView("webSeeds");
	fFiles = MakeList("files", {{B_TRANSLATE("Name"), 300}, {B_TRANSLATE("Size"), 90},
		{B_TRANSLATE("Progress"), 100}, {B_TRANSLATE("Priority"), 110},
		{B_TRANSLATE("Remaining"), 90}}, 2);
	fFiles->ColumnAt(0)->SetWidth(300);

	AddLabeledTab(this, _BuildGeneral(), B_TRANSLATE("General"));
	_ShowAvailability(false);
	AddLabeledTab(this, fTrackers, B_TRANSLATE("Trackers"));
	AddLabeledTab(this, fPeers, B_TRANSLATE("Peers"));
	AddLabeledTab(this, new BScrollView("webSeedsScroll", fWebSeeds, 0, false, true,
		B_NO_BORDER), B_TRANSLATE("HTTP sources"));
	AddLabeledTab(this, fFiles, B_TRANSLATE("Content"));
}


BView*
DetailsView::_BuildGeneral()
{
	// qBittorrent's General tab: a "Transfer" box and an "Information" box
	auto grid = [this](BBox* box, std::initializer_list<const char*> keys, int columns) {
		BGridLayout* layout;
		BView* view = BLayoutBuilder::Grid<>(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
			.GetLayout(&layout)
			.SetInsets(B_USE_SMALL_INSETS)
			.View();
		int i = 0;
		for (const char* key : keys) {
			int column = (i % columns) * 2, row = i / columns;
			BStringView* label = new BStringView(NULL, key);
			label->SetAlignment(B_ALIGN_RIGHT);
			label->SetFont(be_bold_font);
			BStringView* value = new BStringView(key, "");
			value->SetExplicitMinSize(BSize(60, B_SIZE_UNSET));
			value->SetTruncation(B_TRUNCATE_END);
			value->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
			layout->AddView(label, column, row);
			layout->AddView(value, column + 1, row);
			fValues[key] = value;
			i++;
		}
		for (int c = 0; c < columns; c++)
			layout->SetColumnWeight(c * 2 + 1, 1.0f);
		box->AddChild(view);
	};

	BBox* transfer = new BBox("transfer");
	transfer->SetLabel(B_TRANSLATE("Transfer"));
	grid(transfer, {B_TRANSLATE("Time active:"), B_TRANSLATE("ETA:"),
		B_TRANSLATE("Connections:"), B_TRANSLATE("Downloaded:"), B_TRANSLATE("Uploaded:"),
		B_TRANSLATE("Seeds:"), B_TRANSLATE("Download speed:"), B_TRANSLATE("Upload speed:"),
		B_TRANSLATE("Peers:"), B_TRANSLATE("Download limit:"), B_TRANSLATE("Upload limit:"),
		B_TRANSLATE("Wasted:"), B_TRANSLATE("Share ratio:"), B_TRANSLATE("Reannounce in:"),
		B_TRANSLATE("Last seen complete:")}, 3);

	BBox* information = new BBox("information");
	information->SetLabel(B_TRANSLATE("Information"));
	grid(information, {B_TRANSLATE("Total size:"), B_TRANSLATE("Pieces:"),
		B_TRANSLATE("Created by:"), B_TRANSLATE("Added on:"), B_TRANSLATE("Completed on:"),
		B_TRANSLATE("Created on:"), B_TRANSLATE("Private:"), B_TRANSLATE("Info hash v1:"),
		B_TRANSLATE("Info hash v2:"), B_TRANSLATE("Save path:"), B_TRANSLATE("Comment:")},
		3);

	// above the boxes, as in qBittorrent: the pieces it has, and how available they are
	auto bold = [](const char* text) {
		BStringView* label = new BStringView(NULL, text);
		label->SetAlignment(B_ALIGN_RIGHT);
		label->SetFont(be_bold_font);
		return label;
	};
	fProgressBar = new PiecesBar("progressBar");
	fAvailabilityBar = new PiecesBar("availabilityBar");
	fProgressValue = new BStringView("progressValue", "");
	fAvailabilityValue = new BStringView("availabilityValue", "");
	fAvailabilityLabel = bold(B_TRANSLATE("Availability:"));
	// room for "100%" and "999.999" so the bars don't shift
	float valueWidth = fProgressValue->StringWidth("999.999 ");
	fProgressValue->SetExplicitSize(BSize(valueWidth, B_SIZE_UNSET));
	fAvailabilityValue->SetExplicitSize(BSize(valueWidth, B_SIZE_UNSET));
	BGridLayout* bars = BLayoutBuilder::Grid<>(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
		.Add(bold(B_TRANSLATE("Progress:")), 0, 0)
		.Add(fProgressBar, 1, 0)
		.Add(fProgressValue, 2, 0)
		.Add(fAvailabilityLabel, 0, 1)
		.Add(fAvailabilityBar, 1, 1)
		.Add(fAvailabilityValue, 2, 1)
		.SetInsets(B_USE_SMALL_INSETS, 0, B_USE_SMALL_INSETS, 0);
	bars->SetColumnWeight(1, 1.0f);

	return BLayoutBuilder::Group<>(B_VERTICAL, B_USE_SMALL_SPACING)
		.Add(bars)
		.Add(transfer)
		.Add(information)
		.AddGlue()
		.SetInsets(B_USE_SMALL_INSETS)
		.View();
}


void
DetailsView::_SetValue(const char* key, const std::string& text)
{
	auto it = fValues.find(B_TRANSLATE(key));
	if (it != fValues.end())
		_SetText(it->second, text);
}


static std::string
Limit(int64_t bytesPerSecond)
{
	return bytesPerSecond <= 0 ? "∞" : FormatSpeed(bytesPerSecond);
}


void
DetailsView::_UpdateGeneral(Engine& engine, const TorrentInfo* t)
{
	if (t == NULL) {
		for (auto& [key, view] : fValues)
			view->SetText("");
		fProgressBar->SetPieces({}, {});
		fProgressValue->SetText("");
		_ShowAvailability(false);
		return;
	}
	TorrentDetails d;
	engine.Details(t->id, d);
	char buffer[256];

	std::vector<float> have(d.pieceStates.size()), downloading(d.pieceStates.size());
	for (size_t i = 0; i < d.pieceStates.size(); i++) {
		have[i] = d.pieceStates[i] == kPieceHave;
		downloading[i] = d.pieceStates[i] == kPieceDownloading;
	}
	fProgressBar->SetPieces(have, downloading);
	_SetText(fProgressValue, FormatProgress(t->progress));
	// as qBittorrent: only while it downloads (a seed has no availability)
	bool downloadingNow = !d.pieceAvailability.empty() && t->progress < 1
		&& t->state != TorrentState::StoppedDownloading
		&& t->state != TorrentState::CheckingDownloading
		&& t->state != TorrentState::CheckingResumeData;
	_ShowAvailability(downloadingNow);
	if (downloadingNow) {
		int most = *std::max_element(d.pieceAvailability.begin(), d.pieceAvailability.end());
		std::vector<float> available(d.pieceAvailability.size());
		for (size_t i = 0; i < available.size(); i++)
			available[i] = most > 0 ? (float)d.pieceAvailability[i] / most : 0;
		fAvailabilityBar->SetPieces(available, {});
		snprintf(buffer, sizeof(buffer), "%.3f", t->availability);
		_SetText(fAvailabilityValue, buffer);
	}

	std::string active = FormatDuration(t->activeTime);
	if (t->seedingTime > 0)
		active += " (seeded for " + FormatDuration(t->seedingTime) + ")";
	_SetValue("Time active:", active);
	_SetValue("ETA:", FormatDuration(t->eta));
	snprintf(buffer, sizeof(buffer), "%d (%d max)", t->connections, t->connectionsLimit);
	_SetValue("Connections:", buffer);
	_SetValue("Downloaded:", FormatSize(t->downloaded) + " ("
		+ FormatSize(t->downloadedSession) + " this session)");
	_SetValue("Uploaded:", FormatSize(t->uploaded) + " ("
		+ FormatSize(t->uploadedSession) + " this session)");
	snprintf(buffer, sizeof(buffer), "%d (%d total)", t->seeds, std::max(t->seedsTotal, 0));
	_SetValue("Seeds:", buffer);
	snprintf(buffer, sizeof(buffer), "%d (%d total)", t->peers, std::max(t->peersTotal, 0));
	_SetValue("Peers:", buffer);
	int64_t active1 = std::max<int64_t>(t->activeTime, 1);
	_SetValue("Download speed:", FormatSpeed(t->downloadRate) + " ("
		+ FormatSpeed(t->downloadedSession / active1) + " avg.)");
	_SetValue("Upload speed:", FormatSpeed(t->uploadRate) + " ("
		+ FormatSpeed(t->uploadedSession / active1) + " avg.)");
	_SetValue("Download limit:", Limit(d.downloadLimit));
	_SetValue("Upload limit:", Limit(d.uploadLimit));
	_SetValue("Wasted:", FormatSize(t->wasted));
	_SetValue("Share ratio:", FormatRatio(t->ratio));
	_SetValue("Reannounce in:", FormatDuration(t->nextAnnounce));
	_SetValue("Last seen complete:", t->lastSeenComplete > 0
		? FormatDate(t->lastSeenComplete) : B_TRANSLATE("Never"));

	_SetValue("Total size:", d.totalSize >= 0 ? FormatSize(d.totalSize) : "");
	if (d.pieces > 0) {
		snprintf(buffer, sizeof(buffer), "%d × %s (have %d)", d.pieces,
			FormatSize(d.pieceLength).c_str(), d.piecesHave);
		_SetValue("Pieces:", buffer);
	} else
		_SetValue("Pieces:", "");
	_SetValue("Created by:", d.createdBy);
	_SetValue("Added on:", FormatDate(t->addedOn));
	_SetValue("Completed on:", FormatDate(t->completedOn));
	_SetValue("Created on:", FormatDate(d.createdOn));
	_SetValue("Private:", !t->hasMetadata ? "" : d.isPrivate ? B_TRANSLATE("Yes")
		: B_TRANSLATE("No"));
	_SetValue("Info hash v1:", d.hashV1.empty() ? "N/A" : d.hashV1);
	_SetValue("Info hash v2:", d.hashV2.empty() ? "N/A" : d.hashV2);
	_SetValue("Save path:", t->savePath);
	_SetValue("Comment:", d.comment);
}


void
DetailsView::_SetText(BStringView* view, const std::string& text)
{
	if (text != view->Text())
		view->SetText(text.c_str());
}


void
DetailsView::_ShowAvailability(bool show)
{
	if (show == fAvailabilityShown)
		return;
	fAvailabilityShown = show;
	for (BView* view : {(BView*)fAvailabilityLabel, (BView*)fAvailabilityBar,
			(BView*)fAvailabilityValue}) {
		if (show)
			view->Show();
		else
			view->Hide();
	}
}


void
DetailsView::Update(Engine& engine, const TorrentInfo* t)
{
	std::string id = t != NULL ? t->id : "";
	if (id != fId) {
		fTrackers->Clear();
		fPeers->Clear();
		fWebSeeds->MakeEmpty();
		fFiles->Clear();
		fId = id;
	}

	switch (Selection()) {
		case kTabGeneral:
			_UpdateGeneral(engine, t);
			break;

		case kTabTrackers:
		{
			std::vector<RowData> rows;
			if (t != NULL) {
				for (const TrackerInfo& tr : engine.Trackers(id)) {
					auto count = [](int n) { return Cell(n < 0 ? "N/A"
						: std::to_string(n).c_str(), n); };
					rows.push_back({tr.url, {Cell(tr.url.c_str()), Cell(std::to_string(tr.tier),
						tr.tier), Cell(tr.status.c_str()), count(tr.seeds), count(tr.leeches),
						count(tr.downloaded), Cell(tr.message.c_str())}});
				}
			}
			fTrackers->Sync(rows);
			break;
		}

		case kTabPeers:
		{
			std::vector<RowData> rows;
			if (t != NULL) {
				for (const PeerInfo& p : engine.Peers(id)) {
					rows.push_back({p.address, {Cell(p.address.c_str()),
						Cell(p.client.c_str()), Cell(p.connection.c_str()),
						Cell(p.flags.c_str()), Cell(FormatProgress(p.progress), p.progress),
						Cell(FormatSpeed(p.downloadRate), p.downloadRate),
						Cell(FormatSpeed(p.uploadRate), p.uploadRate),
						Cell(FormatSize(p.downloaded), p.downloaded),
						Cell(FormatSize(p.uploaded), p.uploaded)}});
				}
			}
			fPeers->Sync(rows);
			break;
		}

		case kTabWebSeeds:
		{
			std::vector<std::string> seeds;
			if (t != NULL)
				seeds = engine.WebSeeds(id);
			if ((int32)seeds.size() != fWebSeeds->CountItems()) {
				fWebSeeds->MakeEmpty();
				for (const std::string& url : seeds)
					fWebSeeds->AddItem(new BStringItem(url.c_str()));
			}
			break;
		}

		case kTabContent:
		{
			std::vector<RowData> rows;
			if (t != NULL) {
				for (const FileInfo& f : engine.Files(id)) {
					int64_t left = f.priority == kPriorityIgnore ? 0
						: (int64_t)(f.size * (1 - f.progress));
					rows.push_back({std::to_string(f.index), {Cell(f.path.c_str()),
						Cell(FormatSize(f.size), f.size),
						Cell(FormatProgress(f.progress), f.progress),
						Cell(PriorityLabel(f.priority), f.priority),
						Cell(FormatSize(left), left)}});
				}
			}
			fFiles->Sync(rows);
			break;
		}
	}
}


void
DetailsView::HandleMouseDown(BMessage* message, BHandler* target)
{
	if (target != fFiles->ScrollView() || fId.empty()
		|| (message->GetInt32("buttons", 0) & B_SECONDARY_MOUSE_BUTTON) == 0)
		return;
	std::vector<std::string> keys = fFiles->SelectedKeys();
	if (keys.empty())
		return;
	BPopUpMenu* menu = new BPopUpMenu("priority", false, false);
	for (int priority : {kPriorityIgnore, kPriorityNormal, kPriorityHigh, kPriorityMaximum}) {
		BMessage* set = new BMessage(kMsgFilePriority);
		set->AddString("id", fId.c_str());
		set->AddInt32("priority", priority);
		for (const std::string& key : keys)
			set->AddInt32("file", atoi(key.c_str()));
		menu->AddItem(new BMenuItem(PriorityLabel(priority), set));
	}
	menu->SetTargetForItems(fTarget);
	menu->SetAsyncAutoDestruct(true);
	BPoint where = message->GetPoint("be:view_where", BPoint());
	fFiles->ScrollView()->ConvertToScreen(&where);
	menu->Go(where, true, false, true);
}
