// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <Application.h>

class MainWindow;

class App : public BApplication {
public:
	App();
	void ReadyToRun() override;
	void ArgvReceived(int32 argc, char** argv) override;
	void RefsReceived(BMessage* message) override;
	void AboutRequested() override;
	void MessageReceived(BMessage* message) override;

private:
	void _Forward(BMessage* sources);

	MainWindow* fWindow;
	BMessage fPending;             // sources that came before the window
};
