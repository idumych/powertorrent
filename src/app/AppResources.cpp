// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "AppResources.h"

#include "Settings.h"

#include <Application.h>
#include <Bitmap.h>
#include <Directory.h>
#include <File.h>
#include <IconUtils.h>
#include <Resources.h>
#include <Roster.h>

#include <cstring>

static const type_code kVectorIconType = 'VICN';
static const type_code kNovaType = 'DATA';


BBitmap*
LoadIcon(const char* name, float size)
{
	BResources* resources = be_app->AppResources();
	size_t length;
	const void* data = resources != NULL
		? resources->LoadResource(kVectorIconType, name, &length) : NULL;
	if (data == NULL)
		return NULL;
	BBitmap* icon = new BBitmap(BRect(0, 0, size - 1, size - 1), B_RGBA32);
	if (BIconUtils::GetVectorIcon((const uint8*)data, length, icon) != B_OK) {
		delete icon;
		return NULL;
	}
	return icon;
}


BString
NovaDir()
{
	BString dir = SettingsDir() << "/nova3";
	create_directory(dir.String(), 0755);
	BResources* resources = be_app->AppResources();
	int32 id;
	const char* name;
	size_t length;
	for (int32 i = 0; resources != NULL
			&& resources->GetResourceInfo(kNovaType, i, &id, &name, &length); i++) {
		if (strncmp(name, "nova3/", 6) != 0)
			continue;
		const void* data = resources->LoadResource(kNovaType, id, &length);
		BString path = SettingsDir() << "/" << name;
		// rewrite only what changed, so a running search keeps its files
		BFile existing(path.String(), B_READ_ONLY);
		off_t size = 0;
		if (existing.InitCheck() == B_OK && existing.GetSize(&size) == B_OK
			&& size == (off_t)length) {
			char* old = new char[length];
			bool same = existing.Read(old, length) == (ssize_t)length
				&& memcmp(old, data, length) == 0;
			delete[] old;
			if (same)
				continue;
		}
		BFile file(path.String(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
		file.Write(data, length);
	}
	return dir;
}


void
OpenUrl(const char* url)
{
	BString type = "application/x-vnd.Be.URL.";
	BString scheme(url);
	int32 colon = scheme.FindFirst(':');
	if (colon <= 0)
		return;
	scheme.Truncate(colon);
	type << scheme.ToLower();
	const char* argv[] = {url, NULL};
	be_roster->Launch(type.String(), 1, argv);
}
