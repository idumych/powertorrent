// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The search engine, after qBittorrent's src/base/search: Python plugins in
// qBittorrent's format run by its nova3 scripts (nova2.py searches, nova2dl.py
// downloads). No plugins are bundled; the user installs them.
#pragma once

#include <sys/types.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct SearchPlugin {
	std::string id;                // module name, engines/<id>.py
	std::string name, url, version;
	std::vector<std::string> categories;
};

struct SearchResult {
	std::string link, name, engineUrl, descLink;
	int64_t size = -1, seeds = -1, leechers = -1;
	int64_t pubDate = 0;           // seconds since 1970, 0 = unknown
};

// nova2.py's categories, and their labels
extern const char* const kSearchCategories[];
extern const char* const kSearchCategoryLabels[];
extern const int kSearchCategoryCount;
// qBittorrent's official plugins, where its "Check for updates" gets them
extern const char* const kOfficialPlugins;

class SearchEngine {
public:
	SearchEngine(const std::string& novaDir); // nova2.py, nova2dl.py, engines/
	SearchEngine(const std::string& novaDir, const std::string& python); // no lookup
	static std::string FindPython();          // "" if there is none
	bool Available() const { return !fPython.empty(); }
	const std::string& Python() const { return fPython; }
	const std::string& Dir() const { return fDir; }

	std::vector<SearchPlugin> Plugins(std::string* error = nullptr) const;
	// a plugin's .py file: a local path or an http(s) link. Returns "" or the error.
	std::string Install(const std::string& source) const;
	std::string Uninstall(const std::string& id) const;
	// qBittorrent's "Check for updates": installs every plugin in <base>versions.txt
	// that is missing or newer than the installed one. Returns "" or the errors;
	// *changed gets the ids installed.
	std::string Update(const std::string& base, std::vector<std::string>* changed) const;
	// a result's .torrent file through its plugin (nova2dl.py), or any http(s)
	// link when plugin is "": the local path, or "" with *error set. Blocks.
	std::string Download(const std::string& plugin, const std::string& url,
		std::string* error) const;

	// one line of nova2.py's output; false if it isn't a result
	static bool ParseResult(const std::string& line, SearchResult& result);

private:
	std::string fDir, fPython;
};

// A running search: nova2.py in a child process, its output read by a thread.
class SearchJob {
public:
	SearchJob(const SearchEngine& engine, const std::vector<std::string>& plugins,
		const std::string& category, const std::string& query);
	~SearchJob();                  // stops it
	std::vector<SearchResult> Take(); // the results that came since the last call
	bool Running() const { return fRunning; }
	bool Failed() const { return fFailed; } // didn't start, or exited with an error
	void Stop();

private:
	void _Read(int fd);

	pid_t fPid = -1;
	std::thread fReader;
	std::mutex fLock;
	std::vector<SearchResult> fNew;
	std::atomic<bool> fRunning{false}, fFailed{false}, fStopped{false};
};
