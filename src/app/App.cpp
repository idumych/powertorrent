// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "App.h"

#include "Engine.h"

#include "MainWindow.h"
#include "Messages.h"

#include <Alert.h>
#include <Catalog.h>
#include <Path.h>

#include <cstring>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "App"


App::App()
	:
	BApplication(APP_SIGNATURE),
	fWindow(NULL),
	fPending(kMsgAddSources)
{
}


void
App::ReadyToRun()
{
	fWindow = new MainWindow();
	fWindow->Show();
	if (!fPending.IsEmpty())
		_Forward(&fPending);
}


// Tracker and the command line: torrent files, magnet links (Haiku starts the app
// registered for application/x-vnd.Be.URL.magnet with the link as argument)
void
App::ArgvReceived(int32 argc, char** argv)
{
	BMessage sources(kMsgAddSources);
	const char* cwd = CurrentMessage() != NULL
		? CurrentMessage()->GetString("cwd", NULL) : NULL;
	for (int32 i = 1; i < argc; i++) {
		const char* arg = argv[i];
		// links and info hashes as they are, file names from the folder it ran in
		if (strstr(arg, "://") != NULL || NormalizeSource(arg).compare(0, 7, "magnet:") == 0
			|| arg[0] == '/' || cwd == NULL)
			sources.AddString("source", arg);
		else
			sources.AddString("source", BPath(cwd, arg).Path());
	}
	_Forward(&sources);
}


void
App::RefsReceived(BMessage* message)
{
	BMessage sources(kMsgAddSources);
	entry_ref ref;
	for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++)
		sources.AddString("source", BPath(&ref).Path());
	_Forward(&sources);
}


void
App::_Forward(BMessage* sources)
{
	if (fWindow == NULL) {
		const char* source;
		for (int32 i = 0; sources->FindString("source", i, &source) == B_OK; i++)
			fPending.AddString("source", source);
		return;
	}
	if (sources->HasString("source"))
		fWindow->PostMessage(sources);
	fPending.MakeEmpty();
}


void
App::AboutRequested()
{
	// shortcut: a BAlert, as BAboutWindow isn't in R1/beta6's public headers
	BAlert* alert = new BAlert(B_TRANSLATE("About PowerTorrent"),
		"PowerTorrent " APP_VERSION "\n\n"
		"A BitTorrent client for Haiku, after qBittorrent.\n"
		"Copyright 2026 the PowerTorrent contributors.\n\n"
		"Distributed under the GNU GPL, version 2 or later. "
		"Built on libtorrent by Arvid Norberg.",
		B_TRANSLATE("OK"));
	alert->Go(NULL);
}


void
App::MessageReceived(BMessage* message)
{
	if ((message->what == kMsgShowWindow || message->what == kMsgTrayRemoved)
		&& fWindow != NULL) {
		fWindow->PostMessage(message);
		return;
	}
	BApplication::MessageReceived(message);
}


int
main()
{
	App app;
	app.Run();
	return 0;
}
