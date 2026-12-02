// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Host tests for src/core: formatting, states, and two engines moving a file
// over localhost, then picking it up again after a restart.
#include "Engine.h"
#include "Formatting.h"
#include "Search.h"
#include "TextFilter.h"
#include "TorrentState.h"

#include <libtorrent/bencode.hpp>
#include <libtorrent/create_torrent.hpp>
#include <libtorrent/session.hpp>
#include <libtorrent/torrent_handle.hpp>

#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

static int sFailures = 0;

#define CHECK(cond) \
	do { \
		if (!(cond)) { \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
			sFailures++; \
		} \
	} while (0)
#define CHECK_EQ(a, b) \
	do { \
		auto a_ = (a); auto b_ = (b); \
		if (!(a_ == b_)) { \
			fprintf(stderr, "FAIL %s:%d: %s == \"%s\", expected \"%s\"\n", __FILE__, \
				__LINE__, #a, std::string(a_).c_str(), std::string(b_).c_str()); \
			sFailures++; \
		} \
	} while (0)


static void
TestFormat()
{
	CHECK_EQ(FormatSize(0), "0 B");
	CHECK_EQ(FormatSize(1023), "1023 B");
	CHECK_EQ(FormatSize(1782579), "1.7 MiB");
	CHECK_EQ(FormatSize(3LL << 30), "3.00 GiB");
	CHECK_EQ(FormatSize(-1), "Unknown");
	CHECK_EQ(FormatSpeed(12595), "12.3 KiB/s");
	CHECK_EQ(FormatDuration(59), "< 1m");
	CHECK_EQ(FormatDuration(3 * 3600 + 20 * 60), "3h 20m");
	CHECK_EQ(FormatDuration(2 * 86400 + 5 * 3600), "2d 5h");
	CHECK_EQ(FormatDuration(8640000), "∞");
	CHECK_EQ(FormatDuration(-1), "∞");
	CHECK_EQ(FormatProgress(0), "0.0%");
	CHECK_EQ(FormatProgress(0.99999), "99.9%");
	CHECK_EQ(FormatProgress(1), "100%");
	CHECK_EQ(FormatRatio(0.531), "0.53");
	CHECK_EQ(FormatRatio(10000), "∞");

	// four pieces on two pixels average in pairs; two on four repeat; three on two split
	CHECK(ScalePieces({1, 0, 1, 1}, 2) == std::vector<float>({0.5f, 1.0f}));
	CHECK(ScalePieces({1, 0}, 4) == std::vector<float>({1, 1, 0, 0}));
	std::vector<float> split = ScalePieces({1, 0, 1}, 2);
	CHECK(split.size() == 2 && std::abs(split[0] - 2 / 3.0f) < 1e-5
		&& std::abs(split[1] - 2 / 3.0f) < 1e-5);
	CHECK(ScalePieces({}, 3) == std::vector<float>(3, 0.0f));
	CHECK(ScalePieces({1}, 0).empty());
}


static void
TestSources()
{
	std::string hash = "0123456789abcdef0123456789abcdef01234567";
	CHECK_EQ(NormalizeSource("  " + hash + "\n"), "magnet:?xt=urn:btih:" + hash);
	CHECK_EQ(NormalizeSource("/a/b.torrent"), "/a/b.torrent");
	TorrentPeek peek = PeekTorrent("magnet:?xt=urn:btih:" + hash + "&dn=Some+name");
	CHECK_EQ(peek.error, "");
	CHECK_EQ(peek.name, "Some name");
	CHECK(peek.size == -1);
	CHECK(!PeekTorrent("https://example.org/a.torrent").error.empty());
	CHECK(!PeekTorrent("/nonexistent.torrent").error.empty());
}


static void
TestTextFilter()
{
	CHECK(TextFilter("").Matches("anything"));
	CHECK(TextFilter("ubuntu").Matches("Ubuntu 24.04 desktop.iso"));   // anywhere, any case
	CHECK(TextFilter("ub*iso").Matches("Ubuntu 24.04 desktop.iso"));
	CHECK(TextFilter("24.?4").Matches("ubuntu-24.04"));
	CHECK(!TextFilter("24.?4").Matches("ubuntu-24-04x"));
	CHECK(TextFilter("(a+)").Matches("x(a+)y"));      // specials are literal as wildcards
	CHECK(!TextFilter("(a+)").Matches("aaa"));
	CHECK(TextFilter("^ubu.*iso$", true).Matches("Ubuntu.iso"));
	CHECK(!TextFilter("^desktop", true).Matches("Ubuntu desktop"));
	TextFilter broken("([", true);
	CHECK(!broken.IsValid() && !broken.Matches("(["));
}


static const char* kDummyPlugin = R"(#VERSION: 1.3
# AUTHORS: core_test
import os, tempfile
from novaprinter import prettyPrinter


class dummy(object):
    url = 'http://dummy.example'
    name = 'Dummy & Co'
    supported_categories = {'all': '0', 'movies': '6', 'tv': '7'}

    def search(self, what, cat='all'):
        for i in range(3):
            prettyPrinter({'link': 'magnet:?xt=urn:btih:%040d' % i,
                           'name': 'Result %d %s %s' % (i, what, cat),
                           'size': '1.5 MiB', 'seeds': i, 'leech': '-1',
                           'engine_url': self.url,
                           'desc_link': 'http://dummy.example/%d' % i,
                           'pub_date': 1700000000})

    def download_torrent(self, info):
        fd, path = tempfile.mkstemp(suffix='.torrent')
        os.write(fd, info.encode())
        os.close(fd)
        print(path + ' ' + info)
)";


static void
TestSearch()
{
	SearchResult r;
	CHECK(SearchEngine::ParseResult("magnet:?x|A name|1024|5|7|http://e.example", r));
	CHECK(r.name == "A name" && r.size == 1024 && r.seeds == 5 && r.leechers == 7
		&& r.descLink.empty() && r.pubDate == 0);
	CHECK(SearchEngine::ParseResult("l|n|-1|x|3|u|d|1700000000", r));
	CHECK(r.size == -1 && r.seeds == -1 && r.leechers == 3 && r.descLink == "d"
		&& r.pubDate == 1700000000);
	CHECK(!SearchEngine::ParseResult("not|enough|fields", r));

	if (SearchEngine::FindPython().empty()) {
		fprintf(stderr, "SKIP search engine tests: no Python 3.9+\n");
		return;
	}
	char base[] = "/tmp/pt-search-XXXXXX";
	std::string dir = mkdtemp(base);
	std::string copy = "cp data/nova3/*.py '" + dir + "'";
	CHECK(system(copy.c_str()) == 0);
	SearchEngine engine(dir);
	CHECK(engine.Available());
	CHECK(engine.Plugins().empty());

	std::string pluginFile = dir + "/dummy.py";
	std::ofstream(pluginFile) << kDummyPlugin;
	std::string bad = dir + "/bad-name.py";
	std::ofstream(bad) << kDummyPlugin;
	CHECK(engine.Install(bad).find("letters, digits") != std::string::npos);
	std::string broken = dir + "/broken.py";
	std::ofstream(broken) << "def search(:\n";
	CHECK(engine.Install(broken).find("doesn't work") != std::string::npos);
	CHECK_EQ(engine.Install(pluginFile), "");

	auto plugins = engine.Plugins();
	CHECK(plugins.size() == 1);
	if (plugins.size() == 1) {
		CHECK_EQ(plugins[0].id, "dummy");
		CHECK_EQ(plugins[0].name, "Dummy & Co");
		CHECK_EQ(plugins[0].url, "http://dummy.example");
		CHECK_EQ(plugins[0].version, "1.3");
		CHECK(plugins[0].categories == std::vector<std::string>({"movies", "tv"}));
	}
	// a broken update of an installed plugin leaves the installed one in place
	std::string update = dir + "/update";
	mkdir(update.c_str(), 0755);
	std::ofstream(update + "/dummy.py") << "def search(:\n";
	CHECK(engine.Install(update + "/dummy.py").find("doesn't work") != std::string::npos);
	CHECK(engine.Plugins().size() == 1);
	CHECK(access((dir + "/engines/dummy.py.old").c_str(), F_OK) != 0);

	// "Check for updates" from a plugin repository like qBittorrent's
	std::string repo = dir + "/repo", other = kDummyPlugin;
	mkdir(repo.c_str(), 0755);
	other.replace(other.find("#VERSION: 1.3"), 13, "# VERSION: 2.0"); // as real plugins write it
	other.replace(other.find("class dummy"), 11, "class other");
	std::ofstream(repo + "/other.py") << other;
	std::ofstream(repo + "/dummy.py") << kDummyPlugin;
	std::ofstream(repo + "/versions.txt") << "dummy: 1.3\n# a comment\nother: 2.0\n";
	std::string serve = SearchEngine::FindPython() + " -m http.server 18764 --bind 127.0.0.1"
		" --directory '" + repo + "' >/dev/null 2>&1 & echo $! >'" + dir + "/server.pid'";
	CHECK(system(serve.c_str()) == 0);
	std::string repoUrl = "http://127.0.0.1:18764/", probe;
	for (int i = 0; i < 50 && probe.empty(); i++) {
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		probe = engine.Download("", repoUrl + "versions.txt", nullptr);
	}
	::remove(probe.c_str());
	std::vector<std::string> changed;
	CHECK_EQ(engine.Update(repoUrl, &changed), "");
	CHECK(changed == std::vector<std::string>({"other"}));
	// 1.10 is newer than 1.3
	std::string newer = kDummyPlugin;
	std::ofstream(repo + "/dummy.py") << newer.replace(newer.find("1.3"), 3, "1.10");
	std::ofstream(repo + "/versions.txt") << "dummy: 1.10\nother: 2.0\n";
	changed.clear();
	CHECK_EQ(engine.Update(repoUrl, &changed), "");
	CHECK(changed == std::vector<std::string>({"dummy"}));
	changed.clear();
	CHECK_EQ(engine.Update(repoUrl, &changed), "");
	CHECK(changed.empty());
	std::map<std::string, std::string> versions;
	for (const SearchPlugin& p : engine.Plugins())
		versions[p.id] = p.version;
	CHECK(versions == (std::map<std::string, std::string>{{"dummy", "1.10"}, {"other", "2.0"}}));
	std::ifstream pidFile(dir + "/server.pid");
	int serverPid = 0;
	pidFile >> serverPid;
	if (serverPid > 0)
		kill(serverPid, SIGTERM);
	CHECK(!engine.Update("http://127.0.0.1:9/", &changed).empty());
	CHECK_EQ(engine.Uninstall("other"), "");

	SearchJob job(engine, {"dummy"}, "movies", "big  buck");
	std::vector<SearchResult> results;
	for (int i = 0; i < 100 && (job.Running() || results.empty()); i++) {
		auto more = job.Take();
		results.insert(results.end(), more.begin(), more.end());
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
	}
	auto more = job.Take();
	results.insert(results.end(), more.begin(), more.end());
	CHECK(!job.Running() && !job.Failed());
	CHECK(results.size() == 3);
	if (results.size() == 3) {
		CHECK_EQ(results[1].name, "Result 1 big%20buck movies");  // nova2 quotes the query
		CHECK(results[1].size == 1572864 && results[1].seeds == 1 && results[1].leechers == -1);
		CHECK_EQ(results[1].engineUrl, "http://dummy.example");
		CHECK(results[1].pubDate == 1700000000);
	}

	std::string error;
	std::string path = engine.Download("dummy", "http://dummy.example/x", &error);
	CHECK(!path.empty());
	std::ifstream downloaded(path);
	std::string content((std::istreambuf_iterator<char>(downloaded)),
		std::istreambuf_iterator<char>());
	CHECK_EQ(content, "http://dummy.example/x");
	::remove(path.c_str());
	CHECK(engine.Download("", "http://127.0.0.1:9/none.torrent", &error).empty()
		&& !error.empty());

	SearchJob none(engine, {}, "all", "x");
	CHECK(none.Failed());
	CHECK_EQ(engine.Uninstall("dummy"), "");
	CHECK(engine.Plugins().empty());
	std::string rm = "rm -rf '" + dir + "'";
	CHECK(system(rm.c_str()) == 0);
}


static void
TestStates()
{
	StateInputs in;
	CHECK(DeriveState(in) == TorrentState::StalledDownloading);
	in.downloadRate = 5;
	CHECK(DeriveState(in) == TorrentState::Downloading);
	in.stopped = true;
	CHECK(DeriveState(in) == TorrentState::StoppedDownloading);
	in.finished = true;
	CHECK(DeriveState(in) == TorrentState::StoppedUploading);
	CHECK_EQ(std::string(StateLabel(DeriveState(in))), "Completed");
	in.stopped = false;
	CHECK(DeriveState(in) == TorrentState::StalledUploading);
	in.checkingFiles = true;
	in.hasFinishedStatus = true;
	CHECK(DeriveState(in) == TorrentState::CheckingUploading);
	in.error = true;
	CHECK(DeriveState(in) == TorrentState::Error);
	StateInputs magnet;
	magnet.hasMetadata = false;
	CHECK(DeriveState(magnet) == TorrentState::DownloadingMetadata);

	CHECK(MatchesFilter(kFilterSeeding, TorrentState::StalledUploading, 0));
	CHECK(!MatchesFilter(kFilterSeeding, TorrentState::StoppedUploading, 0));
	CHECK(MatchesFilter(kFilterCompleted, TorrentState::StoppedUploading, 0));
	CHECK(MatchesFilter(kFilterDownloading, TorrentState::StoppedDownloading, 0));
	CHECK(MatchesFilter(kFilterActive, TorrentState::StalledDownloading, 10));
	CHECK(!MatchesFilter(kFilterActive, TorrentState::StalledDownloading, 0));
	CHECK(MatchesFilter(kFilterInactive, TorrentState::StoppedDownloading, 0));
	CHECK(MatchesFilter(kFilterStopped, TorrentState::StoppedUploading, 0));
	CHECK(!MatchesFilter(kFilterRunning, TorrentState::StoppedUploading, 0));
}


static std::string
MakeTorrent(const std::string& dir, const std::string& name, int size)
{
	std::string path = dir + "/" + name;
	{
		std::ofstream out(path, std::ios::binary);
		for (int i = 0; i < size; i++)
			out.put((char)(i * 7 + i / 300));
	}
	lt::file_storage fs;
	lt::add_files(fs, path);
	lt::create_torrent t(fs, 16384);
	t.set_creator("core_test");
	t.set_comment("a test");
	lt::set_piece_hashes(t, dir);
	std::string torrent = dir + "/" + name + ".torrent";
	std::ofstream out(torrent, std::ios::binary);
	lt::bencode(std::ostream_iterator<char>(out), t.generate());
	return torrent;
}


static bool
SameFile(const std::string& a, const std::string& b)
{
	std::ifstream fa(a, std::ios::binary), fb(b, std::ios::binary);
	std::string sa((std::istreambuf_iterator<char>(fa)), std::istreambuf_iterator<char>());
	std::string sb((std::istreambuf_iterator<char>(fb)), std::istreambuf_iterator<char>());
	return !sa.empty() && sa == sb;
}


static std::map<Engine*, std::vector<EngineEvent>> sEvents; // all Pump() returned


static void
Pump(Engine& engine)
{
	for (const EngineEvent& e : engine.Pump())
		sEvents[&engine].push_back(e);
}


static bool
HadFinished(Engine& engine)
{
	for (const EngineEvent& e : sEvents[&engine])
		if (e.type == EngineEvent::kFinished)
			return true;
	return false;
}


template<typename F>
static bool
WaitFor(Engine& a, Engine* b, F done, int seconds)
{
	for (int i = 0; i < seconds * 10; i++) {
		Pump(a);
		if (b != nullptr)
			Pump(*b);
		if (done())
			return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
	}
	return false;
}


static void
TestTransfer()
{
	char base[] = "/tmp/pt-test-XXXXXX";
	std::string root = mkdtemp(base);
	std::string seedData = root + "/seed", seedState = root + "/seed-state";
	std::string leechData = root + "/leech", leechState = root + "/leech-state";
	for (const std::string& d : {seedData, seedState, leechData, leechState})
		mkdir(d.c_str(), 0755);
	std::string torrent = MakeTorrent(seedData, "payload.bin", 700000);

	EngineSettings settings;
	settings.dht = settings.lsd = settings.upnp = settings.pex = false;
	{
		Engine seeder(seedState, settings);
		Engine leecher(leechState, settings);

		TorrentPeek peek = PeekTorrent(torrent);
		CHECK(peek.name == "payload.bin" && peek.size == 700000 && peek.files == 1);
		CHECK_EQ(seeder.Add(torrent, seedData), "");
		CHECK_EQ(seeder.Add(torrent, seedData), "This torrent is already in the list.");
		CHECK(seeder.Add(root + "/missing.torrent", seedData).find("not a torrent") != std::string::npos);
		CHECK(seeder.Add("magnet:?xt=bogus", seedData).find("not valid") != std::string::npos);
		CHECK(WaitFor(seeder, nullptr, [&] {
			auto list = seeder.Torrents();
			return list.size() == 1 && list[0].state == TorrentState::StalledUploading;
		}, 20));

		// the seeder checked complete data: that's no "download completed"
		CHECK(!HadFinished(seeder));
		CHECK_EQ(leecher.Add(torrent, leechData, "Test"), "");
		std::string id = leecher.Torrents().at(0).id;
		// no peers yet: 0 copies (it was -1, "not computed", before it was asked for)
		CHECK(WaitFor(leecher, nullptr, [&] {
			return leecher.Torrents()[0].availability == 0;
		}, 5));
		leecher.Session().get_torrents().at(0).connect_peer(
			lt::tcp::endpoint(lt::make_address("127.0.0.1"), seeder.ListenPort()));
		CHECK(WaitFor(leecher, &seeder, [&] {
			auto list = leecher.Torrents();
			return list[0].state == TorrentState::StalledUploading
				|| list[0].state == TorrentState::Uploading;
		}, 30));
		CHECK(SameFile(seedData + "/payload.bin", leechData + "/payload.bin"));
		CHECK(WaitFor(leecher, &seeder, [&] { return HadFinished(leecher); }, 5));
		CHECK(!HadFinished(seeder));

		TorrentInfo t = leecher.Torrents().at(0);
		CHECK_EQ(t.name, "payload.bin");
		CHECK_EQ(t.category, "Test");
		CHECK(t.size == 700000 && t.done == 700000);
		// the all-time counters are brought up to date once a second
		CHECK(WaitFor(leecher, &seeder, [&] {
			return leecher.Torrents()[0].downloaded >= 700000;
		}, 5));
		CHECK(t.connectionsLimit == settings.maxConnectionsPerTorrent);
		TorrentDetails details;
		CHECK(leecher.Details(id, details));
		CHECK(details.totalSize == 700000);
		CHECK_EQ(details.createdBy, "core_test");
		CHECK_EQ(details.comment, "a test");
		CHECK(details.pieces == (700000 + 16383) / 16384);
		CHECK(details.hashV1.size() == 40);    // a hybrid torrent: the id is its v2 hash
		CHECK(details.hashV2.compare(0, 40, id) == 0);
		auto files = leecher.Files(id);
		CHECK(files.size() == 1 && files[0].progress == 1.0
			&& files[0].priority == kPriorityNormal);
		CHECK(seeder.Peers(seeder.Torrents().at(0).id).size() <= 1);
		CHECK(details.pieceStates == std::vector<uint8_t>(details.pieces, kPieceHave));
		CHECK(details.pieceAvailability.empty()); // a seed keeps no availability

		// a magnet link with only the v1 hash of this hybrid torrent: the metadata
		// brings the v2 hash, but the id stays the v1 hash and the resume data is saved
		std::string v1 = details.hashV1;
		std::string magnetData = root + "/magnet", magnetState = root + "/magnet-state";
		mkdir(magnetData.c_str(), 0755);
		mkdir(magnetState.c_str(), 0755);
		{
			Engine viaMagnet(magnetState, settings);
			CHECK_EQ(viaMagnet.Add("magnet:?xt=urn:btih:" + v1, magnetData), "");
			CHECK_EQ(viaMagnet.Torrents().at(0).id, v1);
			viaMagnet.Session().get_torrents().at(0).connect_peer(
				lt::tcp::endpoint(lt::make_address("127.0.0.1"), seeder.ListenPort()));
			CHECK(WaitFor(viaMagnet, &seeder, [&] {
				auto list = viaMagnet.Torrents();
				return list.size() == 1 && list[0].done == 700000;
			}, 30));
			auto list = viaMagnet.Torrents();
			CHECK(list.size() == 1 && list[0].id == v1 && list[0].name == "payload.bin");
			TorrentDetails md;
			CHECK(viaMagnet.Details(v1, md) && md.hashV2 == details.hashV2);
			CHECK(SameFile(seedData + "/payload.bin", magnetData + "/payload.bin"));
		}
		CHECK(access((magnetState + "/" + v1 + ".fastresume").c_str(), F_OK) == 0);
		CHECK(access((magnetState + "/" + id + ".fastresume").c_str(), F_OK) != 0);
		{
			Engine viaMagnet(magnetState, settings);
			CHECK(WaitFor(viaMagnet, nullptr, [&] {
				auto list = viaMagnet.Torrents();
				return list.size() == 1 && list[0].id == v1 && list[0].done == 700000;
			}, 20));
		}

		leecher.Stop(id);
		CHECK(WaitFor(leecher, nullptr, [&] {
			return leecher.Torrents()[0].state == TorrentState::StoppedUploading;
		}, 10));
		leecher.SetFilePriority(id, 0, kPriorityHigh);
	} // both save their resume data here

	{
		Engine leecher(leechState, settings);
		auto list = leecher.Torrents();
		CHECK(list.size() == 1);
		if (list.size() == 1) {
			CHECK_EQ(list[0].category, "Test");
			CHECK(WaitFor(leecher, nullptr, [&] {
				return leecher.Torrents()[0].state == TorrentState::StoppedUploading;
			}, 10));
			CHECK(leecher.Files(list[0].id).at(0).priority == kPriorityHigh);
			leecher.Remove(list[0].id, true);
			CHECK(leecher.Torrents().empty());
			std::this_thread::sleep_for(std::chrono::milliseconds(500));
			CHECK(access((leechState + "/" + list[0].id + ".fastresume").c_str(), F_OK) != 0);
			CHECK(access((leechData + "/payload.bin").c_str(), F_OK) != 0);
		}
	}
	std::string rm = "rm -rf '" + root + "'";
	CHECK(system(rm.c_str()) == 0);
}


int
main()
{
	TestFormat();
	TestStates();
	TestSources();
	TestTextFilter();
	TestSearch();
	TestTransfer();
	if (sFailures == 0)
		printf("all core tests passed\n");
	return sFailures == 0 ? 0 : 1;
}
