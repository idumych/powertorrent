// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The tabs under the torrent list, after qBittorrent's PropertiesWidget: General,
// Trackers, Peers, HTTP sources and Content. Only the visible tab is refreshed.
#pragma once

#include "Engine.h"

#include <TabView.h>

#include <map>
#include <string>

class BListView;
class BStringView;
class KeyedList;
class PiecesBar;

class DetailsView : public BTabView {
public:
	DetailsView(BHandler* target);  // gets kMsgFilePriority
	void Update(Engine& engine, const TorrentInfo* torrent); // NULL clears
	// a secondary click in the Content tab: offers the file priorities
	void HandleMouseDown(BMessage* message, BHandler* target);

private:
	BView* _BuildGeneral();
	void _UpdateGeneral(Engine& engine, const TorrentInfo* t);
	void _SetValue(const char* key, const std::string& text);
	void _SetText(BStringView* view, const std::string& text);
	void _ShowAvailability(bool show);

	BHandler* fTarget;
	std::string fId;
	std::map<std::string, BStringView*> fValues;
	PiecesBar* fProgressBar;
	PiecesBar* fAvailabilityBar;
	BStringView* fProgressValue;
	BStringView* fAvailabilityLabel;
	BStringView* fAvailabilityValue;
	bool fAvailabilityShown = true;
	KeyedList* fTrackers;
	KeyedList* fPeers;
	BListView* fWebSeeds;
	KeyedList* fFiles;
};
