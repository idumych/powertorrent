// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#define APP_SIGNATURE "application/x-vnd.PowerTorrent"
#define APP_VERSION "0.1.0"

enum {
	kMsgRefresh = 'rfsh',
	kMsgOpenTorrent = 'open',
	kMsgOpenLinks = 'olnk',
	kMsgAddSources = 'adds',     // "source" strings: paths, magnet links, hashes
	kMsgAddConfirmed = 'addc',   // "source", "save_path", "category", "stopped"
	kMsgStart = 'strt',
	kMsgStop = 'stop',
	kMsgStartAll = 'stal',
	kMsgStopAll = 'stpa',
	kMsgRemove = 'remv',
	kMsgRemoveConfirmed = 'rmok',
	kMsgRecheck = 'rchk',
	kMsgOpenFolder = 'ofld',
	kMsgSetCategory = 'scat',    // "category"
	kMsgNewCategory = 'ncat',
	kMsgNewCategoryName = 'ncnm', // "text"
	kMsgSettings = 'sett',
	kMsgSettingsChanged = 'setc', // a flattened AppSettings
	kMsgFilterChanged = 'filt',
	kMsgSelectionChanged = 'slct',
	kMsgToggleSidebar = 'tsid',
	kMsgToggleStatusBar = 'tsta',
	kMsgToggleSpeedInTitle = 'ttit',
	kMsgFilePriority = 'fpri',   // "file" int32s, "priority"
	kMsgWebsite = 'webs',
	kMsgBrowse = 'brws',
	kMsgBrowseDone = 'brwd',
	kMsgShowWindow = 'show',
	kMsgToggleDeskbar = 'tdsk',
	kMsgTrayRemoved = 'trrm',    // the tray item's own "Remove from Deskbar"
	kMsgFilterText = 'fltt',
	kMsgFilterBy = 'fltb',       // "by": 0 name, 1 save path
	kMsgFilterRegex = 'fltr',
	kMsgFocusFilter = 'fltf',
	kMsgSearch = 'srch',
	kMsgDownloaded = 'dwnd'      // "source" (a local .torrent) or "error", "url"
};
