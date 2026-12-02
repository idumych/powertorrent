// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The BitTorrent engine: a libtorrent session plus resume data, after
// qBittorrent's BitTorrent::SessionImpl. No Haiku headers, so `make test` runs
// it on any host. Not thread-safe: call it from one thread (the main window's).
#pragma once

#include "TorrentState.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace libtorrent { class session; }

struct EngineSettings {
	int listenPort = 0;            // 0 = let the system pick
	bool upnp = true;              // UPnP and NAT-PMP
	bool dht = true;
	bool pex = true;               // takes effect at the next start
	bool lsd = true;
	int encryption = 0;            // 0 allow, 1 require, 2 disable (qBittorrent's order)
	int maxConnections = 500;
	int maxConnectionsPerTorrent = 100;
	int maxUploads = 20;
	int maxUploadsPerTorrent = 4;
	int64_t downloadLimit = 0;     // bytes per second, 0 = unlimited
	int64_t uploadLimit = 0;
};

struct TorrentInfo {
	std::string id;                // info hash, hex
	std::string name;
	std::string category;
	std::string savePath;
	std::string tracker;           // the one last announced to
	std::string error;
	TorrentState state = TorrentState::StalledDownloading;
	int64_t size = 0;              // what is wanted (selected files)
	int64_t done = 0;              // of what is wanted
	double progress = 0;
	int seeds = 0, seedsTotal = -1; // connected, and in the swarm (-1 unknown)
	int peers = 0, peersTotal = -1;
	int64_t downloadRate = 0, uploadRate = 0;
	int64_t eta = -1;              // seconds, -1 = infinite
	double ratio = 0;
	int64_t downloaded = 0, uploaded = 0;               // all time
	int64_t downloadedSession = 0, uploadedSession = 0;
	int64_t addedOn = 0, completedOn = 0, lastSeenComplete = 0;
	int64_t activeTime = 0, seedingTime = 0;
	int64_t wasted = 0;
	int connections = 0, connectionsLimit = 0;
	double availability = 0;
	int64_t nextAnnounce = 0;      // seconds
	bool hasMetadata = true;
};

enum PieceState : uint8_t { kPieceMissing, kPieceDownloading, kPieceHave };

struct TorrentDetails {              // what the General tab adds to TorrentInfo
	int64_t totalSize = -1;          // of every file; -1 before the metadata
	int pieces = 0;
	int pieceLength = 0;
	int piecesHave = 0;
	std::string createdBy, comment, hashV1, hashV2;
	int64_t createdOn = 0;
	bool isPrivate = false;
	int64_t downloadLimit = 0, uploadLimit = 0;
	std::vector<uint8_t> pieceStates; // a PieceState per piece
	std::vector<int> pieceAvailability; // peers that have each piece; empty for a seed
};

struct TrackerInfo {
	std::string url, status, message;
	int tier = 0;
	int seeds = -1, leeches = -1, downloaded = -1;
};

struct PeerInfo {
	std::string address, client, flags, connection;
	double progress = 0;
	int64_t downloadRate = 0, uploadRate = 0, downloaded = 0, uploaded = 0;
};

// libtorrent's values for qBittorrent's "Do not download", "Normal", "High", "Maximum"
enum FilePriority { kPriorityIgnore = 0, kPriorityNormal = 4, kPriorityHigh = 6,
	kPriorityMaximum = 7 };

struct FileInfo {
	int index = 0;
	std::string path;              // inside the torrent
	int64_t size = 0;
	double progress = 0;
	int priority = kPriorityNormal;
};

struct SessionStats {
	int64_t downloadRate = 0, uploadRate = 0;
	int64_t downloadedSession = 0, uploadedSession = 0;
	int dhtNodes = 0;
};

struct EngineEvent {                 // for notifications
	enum Type { kFinished, kAdded, kError } type;
	std::string id, name, message;
};

struct TorrentPeek {                 // what the add window shows before adding
	std::string name, error;
	int64_t size = -1;               // -1 = not known yet (a magnet link)
	int files = 0;
};

// "magnet:", a .torrent file's path, or a bare 40-character info hash
TorrentPeek PeekTorrent(const std::string& source);
std::string NormalizeSource(const std::string& source); // info hash -> magnet link

class Engine {
public:
	Engine(const std::string& stateDir, const EngineSettings& settings);
	~Engine();                       // saves resume data, waits up to 10 s

	void Apply(const EngineSettings& settings);

	// A .torrent file's path or a magnet link. Returns "" or what went wrong.
	std::string Add(const std::string& source, const std::string& savePath,
		const std::string& category = "", bool stopped = false);
	void Remove(const std::string& id, bool deleteFiles);
	void Stop(const std::string& id);
	void Start(const std::string& id);
	void Recheck(const std::string& id);
	void SetCategory(const std::string& id, const std::string& category);
	void SetFilePriority(const std::string& id, int file, int priority);

	// Handle alerts (resume data, metadata, finished downloads); call often.
	std::vector<EngineEvent> Pump();

	std::vector<TorrentInfo> Torrents() const;
	bool Details(const std::string& id, TorrentDetails& out) const;
	std::vector<TrackerInfo> Trackers(const std::string& id) const;
	std::vector<PeerInfo> Peers(const std::string& id) const;
	std::vector<std::string> WebSeeds(const std::string& id) const;
	std::vector<FileInfo> Files(const std::string& id) const;
	SessionStats Stats() const;
	int ListenPort() const;

	libtorrent::session& Session() { return *fSession; } // for the tests

	struct Private;

private:
	std::unique_ptr<libtorrent::session> fSession;
	std::unique_ptr<Private> fPrivate;
};
