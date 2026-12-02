// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "TorrentState.h"


TorrentState
DeriveState(const StateInputs& in)
{
	if (in.checkingResumeData)
		return TorrentState::CheckingResumeData;
	if (in.error)
		return TorrentState::Error;
	if (!in.hasMetadata)
		return in.stopped ? TorrentState::StoppedDownloading
			: TorrentState::DownloadingMetadata;
	if (in.checkingFiles && !in.stopped)
		return in.hasFinishedStatus ? TorrentState::CheckingUploading
			: TorrentState::CheckingDownloading;
	if (in.finished) {
		if (in.stopped)
			return TorrentState::StoppedUploading;
		return in.uploadRate > 0 ? TorrentState::Uploading
			: TorrentState::StalledUploading;
	}
	if (in.stopped)
		return TorrentState::StoppedDownloading;
	return in.downloadRate > 0 ? TorrentState::Downloading
		: TorrentState::StalledDownloading;
}


const char*
StateLabel(TorrentState state)
{
	switch (state) {
		case TorrentState::Downloading: return "Downloading";
		case TorrentState::DownloadingMetadata: return "Downloading metadata";
		case TorrentState::StalledDownloading: return "Stalled";
		case TorrentState::Uploading:
		case TorrentState::StalledUploading: return "Seeding";
		case TorrentState::CheckingResumeData: return "Checking resume data";
		case TorrentState::CheckingUploading:
		case TorrentState::CheckingDownloading: return "Checking";
		case TorrentState::StoppedDownloading: return "Stopped";
		case TorrentState::StoppedUploading: return "Completed";
		case TorrentState::Error: return "Errored";
	}
	return "";
}


const char*
FilterLabel(StatusFilter filter)
{
	static const char* labels[] = {"All", "Downloading", "Seeding", "Completed",
		"Running", "Stopped", "Active", "Inactive", "Stalled", "Stalled uploading",
		"Stalled downloading", "Checking", "Errored"};
	return filter < kFilterCount ? labels[filter] : "";
}


static bool
IsDownloading(TorrentState s)
{
	return s == TorrentState::Downloading || s == TorrentState::DownloadingMetadata
		|| s == TorrentState::StalledDownloading
		|| s == TorrentState::CheckingDownloading
		|| s == TorrentState::StoppedDownloading;
}


static bool
IsActive(TorrentState s, int64_t uploadRate)
{
	if (s == TorrentState::StalledDownloading)
		return uploadRate > 0;
	return s == TorrentState::Downloading || s == TorrentState::DownloadingMetadata
		|| s == TorrentState::Uploading;
}


static bool
IsStopped(TorrentState s)
{
	return s == TorrentState::StoppedDownloading || s == TorrentState::StoppedUploading;
}


bool
MatchesFilter(StatusFilter filter, TorrentState s, int64_t uploadRate)
{
	switch (filter) {
		case kFilterAll: return true;
		case kFilterDownloading: return IsDownloading(s);
		case kFilterSeeding:
			return s == TorrentState::Uploading || s == TorrentState::StalledUploading
				|| s == TorrentState::CheckingUploading;
		case kFilterCompleted:
			return s == TorrentState::Uploading || s == TorrentState::StalledUploading
				|| s == TorrentState::CheckingUploading
				|| s == TorrentState::StoppedUploading;
		case kFilterRunning: return !IsStopped(s);
		case kFilterStopped: return IsStopped(s);
		case kFilterActive: return IsActive(s, uploadRate);
		case kFilterInactive: return !IsActive(s, uploadRate);
		case kFilterStalled:
			return s == TorrentState::StalledUploading
				|| s == TorrentState::StalledDownloading;
		case kFilterStalledUploading: return s == TorrentState::StalledUploading;
		case kFilterStalledDownloading: return s == TorrentState::StalledDownloading;
		case kFilterChecking:
			return s == TorrentState::CheckingUploading
				|| s == TorrentState::CheckingDownloading
				|| s == TorrentState::CheckingResumeData;
		case kFilterErrored: return s == TorrentState::Error;
		case kFilterCount: break;
	}
	return false;
}
