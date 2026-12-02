// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "Settings.h"

#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <Path.h>

#include <cstdlib>
#include <ctime>


AppSettings::AppSettings()
	:
	frame(0, 0, -1, -1)
{
	BPath path;
	if (find_directory(B_USER_DIRECTORY, &path) == B_OK)
		path.Append("Downloads");
	savePath = path.Path();
	// qBittorrent picks a random port on the first run, so clients differ
	srand(time(NULL));
	engine.listenPort = 10000 + rand() % 50000;
}


void
AppSettings::Archive(BMessage* m) const
{
	m->MakeEmpty();
	m->AddInt32("port", engine.listenPort);
	m->AddBool("upnp", engine.upnp);
	m->AddBool("dht", engine.dht);
	m->AddBool("pex", engine.pex);
	m->AddBool("lsd", engine.lsd);
	m->AddInt32("encryption", engine.encryption);
	m->AddInt32("max_connections", engine.maxConnections);
	m->AddInt32("max_connections_torrent", engine.maxConnectionsPerTorrent);
	m->AddInt32("max_uploads", engine.maxUploads);
	m->AddInt32("max_uploads_torrent", engine.maxUploadsPerTorrent);
	m->AddInt64("download_limit", engine.downloadLimit);
	m->AddInt64("upload_limit", engine.uploadLimit);
	m->AddString("save_path", savePath);
	m->AddBool("show_add_window", showAddWindow);
	m->AddBool("start_stopped", startStopped);
	m->AddBool("show_sidebar", showSidebar);
	m->AddBool("show_status_bar", showStatusBar);
	m->AddBool("speed_in_title", speedInTitle);
	m->AddBool("show_in_deskbar", showInDeskbar);
	m->AddInt32("filter_by", filterBy);
	m->AddBool("filter_regex", filterRegex);
	if (frame.IsValid())
		m->AddRect("frame", frame);
	m->AddMessage("columns", &columns);
	for (const BString& category : categories)
		m->AddString("category", category);
}


void
AppSettings::Unarchive(const BMessage* m)
{
	AppSettings d; // missing fields keep their defaults
	engine.listenPort = m->GetInt32("port", d.engine.listenPort);
	engine.upnp = m->GetBool("upnp", d.engine.upnp);
	engine.dht = m->GetBool("dht", d.engine.dht);
	engine.pex = m->GetBool("pex", d.engine.pex);
	engine.lsd = m->GetBool("lsd", d.engine.lsd);
	engine.encryption = m->GetInt32("encryption", d.engine.encryption);
	engine.maxConnections = m->GetInt32("max_connections", d.engine.maxConnections);
	engine.maxConnectionsPerTorrent = m->GetInt32("max_connections_torrent",
		d.engine.maxConnectionsPerTorrent);
	engine.maxUploads = m->GetInt32("max_uploads", d.engine.maxUploads);
	engine.maxUploadsPerTorrent = m->GetInt32("max_uploads_torrent",
		d.engine.maxUploadsPerTorrent);
	engine.downloadLimit = m->GetInt64("download_limit", d.engine.downloadLimit);
	engine.uploadLimit = m->GetInt64("upload_limit", d.engine.uploadLimit);
	savePath = m->GetString("save_path", d.savePath.String());
	showAddWindow = m->GetBool("show_add_window", d.showAddWindow);
	startStopped = m->GetBool("start_stopped", d.startStopped);
	showSidebar = m->GetBool("show_sidebar", d.showSidebar);
	showStatusBar = m->GetBool("show_status_bar", d.showStatusBar);
	speedInTitle = m->GetBool("speed_in_title", d.speedInTitle);
	showInDeskbar = m->GetBool("show_in_deskbar", d.showInDeskbar);
	filterBy = m->GetInt32("filter_by", d.filterBy);
	filterRegex = m->GetBool("filter_regex", d.filterRegex);
	frame = m->GetRect("frame", d.frame);
	columns.MakeEmpty();
	m->FindMessage("columns", &columns);
	categories.clear();
	const char* category;
	for (int32 i = 0; m->FindString("category", i, &category) == B_OK; i++)
		categories.push_back(category);
}


BString
SettingsDir()
{
	BPath path;
	find_directory(B_USER_SETTINGS_DIRECTORY, &path, true);
	path.Append("PowerTorrent");
	create_directory(path.Path(), 0755);
	return path.Path();
}


BString
StateDir()
{
	BString dir = SettingsDir() << "/torrents";
	create_directory(dir.String(), 0755);
	return dir;
}


void
LoadSettings(AppSettings& settings)
{
	BFile file((SettingsDir() << "/settings").String(), B_READ_ONLY);
	BMessage archive;
	if (file.InitCheck() == B_OK && archive.Unflatten(&file) == B_OK)
		settings.Unarchive(&archive);
}


void
SaveSettings(const AppSettings& settings)
{
	BMessage archive;
	settings.Archive(&archive);
	BString path = SettingsDir() << "/settings";
	BString temp = path;
	temp << ".tmp";
	BFile file(temp.String(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	if (file.InitCheck() == B_OK && archive.Flatten(&file) == B_OK) {
		file.Unset();
		rename(temp.String(), path.String());
	}
}
