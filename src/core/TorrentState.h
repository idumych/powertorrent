// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A torrent's state and the sidebar's status filters, after qBittorrent's
// TorrentImpl::updateState() and TorrentFilter::matchState(). PowerTorrent has
// no queueing and no forced start, so those states don't occur.
#pragma once

#include <cstdint>

enum class TorrentState {
	Downloading,
	DownloadingMetadata,
	StalledDownloading,
	Uploading,
	StalledUploading,
	CheckingResumeData,
	CheckingUploading,
	CheckingDownloading,
	StoppedDownloading,
	StoppedUploading,
	Error
};

struct StateInputs {
	bool checkingResumeData = false;
	bool error = false;
	bool hasMetadata = true;
	bool stopped = false;
	bool checkingFiles = false;
	bool finished = false;          // everything wanted is downloaded
	bool hasFinishedStatus = false; // was finished before this check started
	int64_t downloadRate = 0;
	int64_t uploadRate = 0;
};

TorrentState DeriveState(const StateInputs& in);
const char* StateLabel(TorrentState state); // the Status column's text

enum StatusFilter {
	kFilterAll,
	kFilterDownloading,
	kFilterSeeding,
	kFilterCompleted,
	kFilterRunning,
	kFilterStopped,
	kFilterActive,
	kFilterInactive,
	kFilterStalled,
	kFilterStalledUploading,
	kFilterStalledDownloading,
	kFilterChecking,
	kFilterErrored,
	kFilterCount
};

const char* FilterLabel(StatusFilter filter);
bool MatchesFilter(StatusFilter filter, TorrentState state, int64_t uploadRate);
