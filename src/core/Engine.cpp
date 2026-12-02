// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Follows qBittorrent's src/base/bittorrent/sessionimpl.cpp and torrentimpl.cpp
// for what is saved when, how a state is derived and how numbers are counted.
#include "Engine.h"

#include <libtorrent/alert_types.hpp>
#include <libtorrent/bdecode.hpp>
#include <libtorrent/bencode.hpp>
#include <libtorrent/extensions/smart_ban.hpp>
#include <libtorrent/extensions/ut_metadata.hpp>
#include <libtorrent/extensions/ut_pex.hpp>
#include <libtorrent/fingerprint.hpp>
#include <libtorrent/load_torrent.hpp>
#include <libtorrent/magnet_uri.hpp>
#include <libtorrent/read_resume_data.hpp>
#include <libtorrent/session.hpp>
#include <libtorrent/session_params.hpp>
#include <libtorrent/session_stats.hpp>
#include <libtorrent/torrent_info.hpp>
#include <libtorrent/write_resume_data.hpp>

#include <chrono>
#include <climits>
#include <cstdio>
#include <dirent.h>
#include <fstream>
#include <iterator>
#include <sstream>

// libtorrent 2.1 deprecates calls (torrent_info::creator(), peer_info::ip,
// torrent_name()) whose replacements 2.0 lacks; Ubuntu 24.04 and Debian ship 2.0
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"

namespace lt = libtorrent;
using std::chrono::duration_cast;
using std::chrono::seconds;

static const char* kUserAgent = "PowerTorrent/0.2.0";
static const char* kCategoryKey = "pt-category"; // our field in the .fastresume
static const double kMaxRatio = 9999;

struct Engine::Private {
	std::string stateDir;
	EngineSettings settings;
	std::map<std::string, lt::torrent_handle> handles;
	// the id a torrent was added under: its info hash can change later (a magnet
	// link's v1 hash gains the v2 hash with the metadata), so it isn't recomputed
	std::map<lt::torrent_handle, std::string> ids;
	std::map<std::string, std::string> categories;
	mutable std::map<std::string, bool> finished; // last state seen outside a check
	struct Meta { std::string createdBy, comment; int64_t createdOn = 0; };
	std::map<std::string, Meta> meta; // libtorrent 2.1 keeps these out of torrent_info
	int pendingSaves = 0;
	int pendingPriorities = 0; // file_priority() calls the disk thread hasn't applied
	std::chrono::steady_clock::time_point lastPeriodicSave
		= std::chrono::steady_clock::now();
	int dhtNodes = 0;
	int64_t received = 0, sent = 0;
	int64_t downloadRate = 0, uploadRate = 0;
	std::chrono::steady_clock::time_point lastStats;

	std::string ResumePath(const std::string& id) const
	{
		return stateDir + "/" + id + ".fastresume";
	}

	std::string Id(const lt::torrent_handle& handle) const // "" once removed
	{
		auto it = ids.find(handle);
		return it == ids.end() ? "" : it->second;
	}
};


static std::string
Hex(const lt::info_hash_t& hashes)
{
	std::ostringstream out;
	out << hashes.get_best();
	return out.str();
}


static bool
ReadFile(const std::string& path, std::vector<char>& out)
{
	std::ifstream in(path, std::ios::binary);
	if (!in)
		return false;
	out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	return true;
}


// write to a temporary file and rename, so a crash never leaves half a file
static bool
WriteFile(const std::string& path, const std::vector<char>& data)
{
	std::string temp = path + ".tmp";
	std::ofstream out(temp, std::ios::binary | std::ios::trunc);
	out.write(data.data(), data.size());
	out.close(); // the data reaches the disk here: a full disk fails now, not on write()
	if (!out) {
		::remove(temp.c_str());
		return false;
	}
	return rename(temp.c_str(), path.c_str()) == 0;
}


static void
KeepMeta(Engine::Private& p, const std::string& id, const lt::add_torrent_params& atp)
{
#if LIBTORRENT_VERSION_NUM >= 20100
	p.meta[id] = {atp.created_by, atp.comment, (int64_t)atp.creation_date};
#else
	if (atp.ti)
		p.meta[id] = {atp.ti->creator(), atp.ti->comment(), (int64_t)atp.ti->creation_date()};
#endif
}


static lt::settings_pack
MakePack(const EngineSettings& s)
{
	lt::settings_pack pack;
	pack.set_str(lt::settings_pack::user_agent, kUserAgent);
	pack.set_str(lt::settings_pack::peer_fingerprint,
		lt::generate_fingerprint("PW", 0, 2, 0));
	pack.set_int(lt::settings_pack::alert_mask, lt::alert_category::error
		| lt::alert_category::status | lt::alert_category::storage);
	std::string port = std::to_string(s.listenPort);
	pack.set_str(lt::settings_pack::listen_interfaces,
		"0.0.0.0:" + port + ",[::]:" + port);
	pack.set_bool(lt::settings_pack::enable_upnp, s.upnp);
	pack.set_bool(lt::settings_pack::enable_natpmp, s.upnp);
	pack.set_bool(lt::settings_pack::enable_dht, s.dht);
	pack.set_bool(lt::settings_pack::enable_lsd, s.lsd);
	int policy = s.encryption == 1 ? lt::settings_pack::pe_forced
		: s.encryption == 2 ? lt::settings_pack::pe_disabled
		: lt::settings_pack::pe_enabled;
	pack.set_int(lt::settings_pack::in_enc_policy, policy);
	pack.set_int(lt::settings_pack::out_enc_policy, policy);
	pack.set_int(lt::settings_pack::allowed_enc_level, lt::settings_pack::pe_both);
	pack.set_int(lt::settings_pack::connections_limit, s.maxConnections);
	pack.set_int(lt::settings_pack::unchoke_slots_limit, s.maxUploads);
	pack.set_int(lt::settings_pack::download_rate_limit,
		(int)std::min<int64_t>(s.downloadLimit, INT_MAX));
	pack.set_int(lt::settings_pack::upload_rate_limit,
		(int)std::min<int64_t>(s.uploadLimit, INT_MAX));
	return pack;
}


std::string
NormalizeSource(const std::string& source)
{
	size_t start = source.find_first_not_of(" \t\r\n");
	size_t end = source.find_last_not_of(" \t\r\n");
	if (start == std::string::npos)
		return "";
	std::string s = source.substr(start, end - start + 1);
	bool hash = s.size() == 40
		&& s.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos;
	return hash ? "magnet:?xt=urn:btih:" + s : s;
}


TorrentPeek
PeekTorrent(const std::string& source)
{
	TorrentPeek peek;
	std::string s = NormalizeSource(source);
	if (s.compare(0, 7, "magnet:") == 0) {
		lt::error_code ec;
		lt::add_torrent_params atp = lt::parse_magnet_uri(s, ec);
		if (ec)
			peek.error = "This magnet link is not valid: " + ec.message() + ".";
		peek.name = atp.name.empty() ? Hex(atp.info_hashes) : atp.name;
		return peek;
	}
	if (s.compare(0, 7, "http://") == 0 || s.compare(0, 8, "https://") == 0) {
		peek.error = "Download this link first (SearchEngine::Download).";
		return peek;
	}
	try {
		lt::add_torrent_params atp = lt::load_torrent_file(s);
		peek.name = atp.ti->name();
		peek.size = atp.ti->total_size();
		peek.files = atp.ti->num_files();
	} catch (const std::exception& e) {
		peek.error = "This is not a torrent file the program can read ("
			+ std::string(e.what()) + ").";
	}
	return peek;
}


Engine::Engine(const std::string& stateDir, const EngineSettings& settings)
	:
	fPrivate(new Private)
{
	fPrivate->stateDir = stateDir;
	fPrivate->settings = settings;
	fPrivate->lastStats = std::chrono::steady_clock::now();

	lt::session_params params;
	std::vector<char> buffer;
	if (ReadFile(stateDir + "/session.dat", buffer)) {
		try {
			params = lt::read_session_params(buffer, lt::session_handle::save_dht_state);
		} catch (const std::exception&) {
			// a damaged session state only costs the DHT routing table
		}
	}
	params.settings = MakePack(settings);
	params.extensions.clear(); // the defaults, less PeX when it's off
	fSession.reset(new lt::session(std::move(params)));
	fSession->add_extension(&lt::create_ut_metadata_plugin);
	if (settings.pex)
		fSession->add_extension(&lt::create_ut_pex_plugin);
	fSession->add_extension(&lt::create_smart_ban_plugin);

	// the torrents of the last run
	if (DIR* dir = opendir(stateDir.c_str())) {
		while (dirent* entry = readdir(dir)) {
			std::string name = entry->d_name;
			if (name.size() < 12 || name.compare(name.size() - 11, 11, ".fastresume"))
				continue;
			if (!ReadFile(stateDir + "/" + name, buffer))
				continue;
			lt::error_code ec;
			lt::bdecode_node node = lt::bdecode(buffer, ec);
			if (ec)
				continue;
			lt::add_torrent_params atp = lt::read_resume_data(node, ec);
			if (ec)
				continue;
			std::string category(node.dict_find_string_value(kCategoryKey));
			atp.flags &= ~lt::torrent_flags::auto_managed;
			atp.max_connections = settings.maxConnectionsPerTorrent;
			atp.max_uploads = settings.maxUploadsPerTorrent;
			lt::add_torrent_params kept = atp;
			lt::torrent_handle handle = fSession->add_torrent(std::move(atp), ec);
			if (ec)
				continue;
			std::string id = name.substr(0, name.size() - 11);
			KeepMeta(*fPrivate, id, kept);
			fPrivate->handles[id] = handle;
			fPrivate->ids[handle] = id;
			fPrivate->categories[id] = category;
		}
		closedir(dir);
	}
}


Engine::~Engine()
{
	for (auto& [id, handle] : fPrivate->handles) {
		if (handle.is_valid()) {
			handle.save_resume_data(lt::torrent_handle::save_info_dict);
			fPrivate->pendingSaves++;
		}
	}
	auto deadline = std::chrono::steady_clock::now() + seconds(10);
	while ((fPrivate->pendingSaves > 0 || fPrivate->pendingPriorities > 0)
		&& std::chrono::steady_clock::now() < deadline) {
		fSession->wait_for_alert(std::chrono::milliseconds(500));
		Pump();
	}
	WriteFile(fPrivate->stateDir + "/session.dat",
		lt::write_session_params_buf(
			fSession->session_state(lt::session_handle::save_dht_state)));
}


void
Engine::Apply(const EngineSettings& settings)
{
	fSession->apply_settings(MakePack(settings));
	fPrivate->settings = settings;
	for (auto& [id, handle] : fPrivate->handles) {
		handle.set_max_connections(settings.maxConnectionsPerTorrent);
		handle.set_max_uploads(settings.maxUploadsPerTorrent);
	}
}


std::string
Engine::Add(const std::string& input, const std::string& savePath,
	const std::string& category, bool stopped)
{
	lt::add_torrent_params atp;
	std::string source = NormalizeSource(input);
	if (source.compare(0, 7, "magnet:") == 0) {
		lt::error_code ec;
		lt::parse_magnet_uri(source, atp, ec);
		if (ec)
			return "This magnet link is not valid: " + ec.message() + ".";
	} else {
		try {
			atp = lt::load_torrent_file(source);
		} catch (const std::exception& e) {
			return "This is not a torrent file the program can read ("
				+ std::string(e.what()) + ").";
		}
	}
	std::string id = Hex(atp.ti ? atp.ti->info_hashes() : atp.info_hashes);
	if (fPrivate->handles.count(id))
		return "This torrent is already in the list.";

	atp.save_path = savePath;
	atp.max_connections = fPrivate->settings.maxConnectionsPerTorrent;
	atp.max_uploads = fPrivate->settings.maxUploadsPerTorrent;
	atp.flags &= ~(lt::torrent_flags::auto_managed | lt::torrent_flags::paused);
	if (stopped)
		atp.flags |= lt::torrent_flags::paused;

	KeepMeta(*fPrivate, id, atp);
	lt::error_code ec;
	lt::torrent_handle handle = fSession->add_torrent(std::move(atp), ec);
	if (ec) {
		fPrivate->meta.erase(id);
		return "The torrent could not be added: " + ec.message() + ".";
	}
	fPrivate->handles[id] = handle;
	fPrivate->ids[handle] = id;
	fPrivate->categories[id] = category;
	handle.save_resume_data(lt::torrent_handle::save_info_dict);
	fPrivate->pendingSaves++;
	return "";
}


void
Engine::Remove(const std::string& id, bool deleteFiles)
{
	auto it = fPrivate->handles.find(id);
	if (it == fPrivate->handles.end())
		return;
	fSession->remove_torrent(it->second,
		deleteFiles ? lt::session_handle::delete_files : lt::remove_flags_t{});
	fPrivate->ids.erase(it->second);
	fPrivate->handles.erase(it);
	fPrivate->categories.erase(id);
	fPrivate->finished.erase(id);
	fPrivate->meta.erase(id);
	::remove(fPrivate->ResumePath(id).c_str());
}


// look up a torrent and save its resume data after the change
#define WITH_HANDLE(id, code) \
	do { \
		auto it_ = fPrivate->handles.find(id); \
		if (it_ == fPrivate->handles.end()) \
			return; \
		lt::torrent_handle& h = it_->second; \
		code; \
		h.save_resume_data(lt::torrent_handle::save_info_dict); \
		fPrivate->pendingSaves++; \
	} while (0)


void
Engine::Stop(const std::string& id)
{
	WITH_HANDLE(id, h.pause());
}


void
Engine::Start(const std::string& id)
{
	WITH_HANDLE(id, h.resume());
}


void
Engine::Recheck(const std::string& id)
{
	WITH_HANDLE(id, h.force_recheck());
}


void
Engine::SetCategory(const std::string& id, const std::string& category)
{
	WITH_HANDLE(id, fPrivate->categories[id] = category);
}


void
Engine::SetFilePriority(const std::string& id, int file, int priority)
{
	auto it = fPrivate->handles.find(id);
	if (it == fPrivate->handles.end())
		return;
	// saved when file_prio_alert says it has been applied
	it->second.file_priority(lt::file_index_t(file),
		lt::download_priority_t((uint8_t)priority));
	fPrivate->pendingPriorities++;
}


std::vector<EngineEvent>
Engine::Pump()
{
	std::vector<EngineEvent> events;
	std::vector<lt::alert*> alerts;
	fSession->pop_alerts(&alerts);
	for (lt::alert* a : alerts) {
		if (auto* saved = lt::alert_cast<lt::save_resume_data_alert>(a)) {
			fPrivate->pendingSaves--;
			std::string id = fPrivate->Id(saved->handle);
			if (id.empty())
				continue; // removed meanwhile
			lt::entry entry = lt::write_resume_data(saved->params);
			entry[kCategoryKey] = fPrivate->categories[id];
			std::vector<char> data;
			lt::bencode(std::back_inserter(data), entry);
			WriteFile(fPrivate->ResumePath(id), data);
		} else if (lt::alert_cast<lt::save_resume_data_failed_alert>(a)) {
			fPrivate->pendingSaves--;
		} else if (auto* prio = lt::alert_cast<lt::file_prio_alert>(a)) {
			if (fPrivate->pendingPriorities > 0)
				fPrivate->pendingPriorities--;
			prio->handle.save_resume_data(lt::torrent_handle::save_info_dict);
			fPrivate->pendingSaves++;
		} else if (auto* meta = lt::alert_cast<lt::metadata_received_alert>(a)) {
			meta->handle.save_resume_data(lt::torrent_handle::save_info_dict);
			fPrivate->pendingSaves++;
		} else if (auto* done = lt::alert_cast<lt::torrent_finished_alert>(a)) {
			std::string id = fPrivate->Id(done->handle);
			if (id.empty())
				continue;
			// also posted when a check finds the data complete: only report downloads
			if (done->handle.status().total_payload_download > 0)
				events.push_back({EngineEvent::kFinished, id, done->torrent_name(), ""});
			fPrivate->finished[id] = true;
			done->handle.save_resume_data(lt::torrent_handle::save_info_dict);
			fPrivate->pendingSaves++;
		} else if (auto* error = lt::alert_cast<lt::torrent_error_alert>(a)) {
			std::string id = fPrivate->Id(error->handle);
			if (!id.empty())
				events.push_back({EngineEvent::kError, id, error->torrent_name(),
					error->error.message()});
		} else if (auto* stats = lt::alert_cast<lt::session_stats_alert>(a)) {
			static const int dht = lt::find_metric_idx("dht.dht_nodes");
			static const int recv = lt::find_metric_idx("net.recv_payload_bytes");
			static const int sent = lt::find_metric_idx("net.sent_payload_bytes");
			auto counters = stats->counters();
			auto now = std::chrono::steady_clock::now();
			double elapsed = std::chrono::duration<double>(now - fPrivate->lastStats).count();
			if (elapsed > 0.2) {
				fPrivate->downloadRate = (counters[recv] - fPrivate->received) / elapsed;
				fPrivate->uploadRate = (counters[sent] - fPrivate->sent) / elapsed;
			}
			fPrivate->lastStats = now;
			fPrivate->dhtNodes = (int)counters[dht];
			fPrivate->received = counters[recv];
			fPrivate->sent = counters[sent];
		}
	}
	fSession->post_session_stats();

	// what changed without a save of its own (transfer counters), every 5 minutes
	auto now = std::chrono::steady_clock::now();
	if (now - fPrivate->lastPeriodicSave > std::chrono::minutes(5)) {
		fPrivate->lastPeriodicSave = now;
		for (auto& [id, handle] : fPrivate->handles) {
			if (handle.need_save_resume_data()) {
				handle.save_resume_data(lt::torrent_handle::save_info_dict);
				fPrivate->pendingSaves++;
			}
		}
	}
	return events;
}


std::vector<TorrentInfo>
Engine::Torrents() const
{
	std::vector<TorrentInfo> list;
	for (const lt::torrent_status& st : fSession->get_torrent_status(
			[](const lt::torrent_status&) { return true; },
			lt::torrent_handle::query_name | lt::torrent_handle::query_save_path
				| lt::torrent_handle::query_accurate_download_counters
				| lt::torrent_handle::query_distributed_copies)) {
		TorrentInfo t;
		t.id = fPrivate->Id(st.handle);
		if (t.id.empty())
			continue;
		t.name = st.name.empty() ? t.id : st.name;
		auto category = fPrivate->categories.find(t.id);
		if (category != fPrivate->categories.end())
			t.category = category->second;
		t.savePath = st.save_path;
		t.tracker = st.current_tracker;
		if (st.errc)
			t.error = st.errc.message();
		t.hasMetadata = st.has_metadata;

		bool finished = st.state == lt::torrent_status::finished
			|| st.state == lt::torrent_status::seeding;
		bool checking = st.state == lt::torrent_status::checking_files
			|| st.state == lt::torrent_status::checking_resume_data;
		StateInputs in;
		in.checkingResumeData = st.state == lt::torrent_status::checking_resume_data;
		in.error = (bool)st.errc;
		in.hasMetadata = st.has_metadata;
		in.stopped = (bool)(st.flags & lt::torrent_flags::paused);
		in.checkingFiles = st.state == lt::torrent_status::checking_files;
		in.finished = finished;
		in.hasFinishedStatus = fPrivate->finished[t.id];
		in.downloadRate = st.download_payload_rate;
		in.uploadRate = st.upload_payload_rate;
		t.state = DeriveState(in);
		if (!checking)
			fPrivate->finished[t.id] = finished;

		t.size = st.total_wanted;
		t.done = st.total_wanted_done;
		t.progress = st.progress;
		t.seeds = st.num_seeds;
		t.seedsTotal = st.num_complete;
		t.peers = st.num_peers - st.num_seeds;
		t.peersTotal = st.num_incomplete;
		t.downloadRate = st.download_payload_rate;
		t.uploadRate = st.upload_payload_rate;
		if (!finished && t.downloadRate > 0)
			t.eta = (t.size - t.done) / t.downloadRate;

		// TorrentImpl::realRatio(): existing data doesn't make the ratio infinite
		int64_t download = st.all_time_download < st.total_done * 0.01
			? st.total_done : st.all_time_download;
		if (download == 0)
			t.ratio = st.all_time_upload == 0 ? 0 : kMaxRatio;
		else
			t.ratio = std::min((double)st.all_time_upload / download, kMaxRatio);

		t.downloaded = st.all_time_download;
		t.uploaded = st.all_time_upload;
		t.downloadedSession = st.total_payload_download;
		t.uploadedSession = st.total_payload_upload;
		t.addedOn = st.added_time;
		t.completedOn = st.completed_time;
		t.lastSeenComplete = st.last_seen_complete;
		t.activeTime = duration_cast<seconds>(st.active_duration).count();
		t.seedingTime = duration_cast<seconds>(st.seeding_duration).count();
		t.wasted = st.total_failed_bytes + st.total_redundant_bytes;
		t.connections = st.num_connections;
		t.connectionsLimit = st.connections_limit;
		t.availability = st.distributed_copies;
		t.nextAnnounce = duration_cast<seconds>(st.next_announce).count();
		list.push_back(t);
	}
	return list;
}


bool
Engine::Details(const std::string& id, TorrentDetails& out) const
{
	auto it = fPrivate->handles.find(id);
	if (it == fPrivate->handles.end())
		return false;
	const lt::torrent_handle& h = it->second;
	out.downloadLimit = h.download_limit();
	out.uploadLimit = h.upload_limit();
	lt::torrent_status st = h.status(lt::torrent_handle::query_pieces);
	out.piecesHave = st.num_pieces;
	std::shared_ptr<const lt::torrent_info> ti = h.torrent_file();
	if (!ti)
		return true;
	out.totalSize = ti->total_size();
	out.pieces = ti->num_pieces();
	// the General tab's bars (qBittorrent's DownloadedPiecesBar, PieceAvailabilityBar)
	out.pieceStates.assign(out.pieces, kPieceMissing);
	for (int i = 0; i < out.pieces && i < st.pieces.size(); i++)
		if (st.pieces[lt::piece_index_t(i)])
			out.pieceStates[i] = kPieceHave;
	std::vector<lt::partial_piece_info> queue;
	h.get_download_queue(queue);
	for (const lt::partial_piece_info& piece : queue) {
		int i = static_cast<int>(piece.piece_index);
		if (i >= 0 && i < out.pieces && out.pieceStates[i] == kPieceMissing)
			out.pieceStates[i] = kPieceDownloading;
	}
	h.piece_availability(out.pieceAvailability); // empty once it's complete
	out.pieceLength = ti->piece_length();
	auto meta = fPrivate->meta.find(id);
	if (meta != fPrivate->meta.end()) {
		out.createdBy = meta->second.createdBy;
		out.comment = meta->second.comment;
		out.createdOn = meta->second.createdOn;
	}
	out.isPrivate = ti->priv();
	std::ostringstream v1, v2;
	if (ti->info_hashes().has_v1())
		v1 << ti->info_hashes().v1;
	if (ti->info_hashes().has_v2())
		v2 << ti->info_hashes().v2;
	out.hashV1 = v1.str();
	out.hashV2 = v2.str();
	return true;
}


std::vector<TrackerInfo>
Engine::Trackers(const std::string& id) const
{
	std::vector<TrackerInfo> list;
	auto it = fPrivate->handles.find(id);
	if (it == fPrivate->handles.end())
		return list;
	for (const lt::announce_entry& entry : it->second.trackers()) {
		TrackerInfo t;
		t.url = entry.url;
		t.tier = entry.tier;
		bool updating = false, working = false, failed = false;
		for (const lt::announce_endpoint& endpoint : entry.endpoints) {
			for (const lt::announce_infohash& ih : endpoint.info_hashes) {
				updating |= ih.updating;
				working |= ih.start_sent && !ih.last_error;
				failed |= ih.fails > 0 || (bool)ih.last_error;
				if (!ih.message.empty())
					t.message = ih.message;
				else if (ih.last_error)
					t.message = ih.last_error.message();
				t.seeds = std::max(t.seeds, ih.scrape_complete);
				t.leeches = std::max(t.leeches, ih.scrape_incomplete);
				t.downloaded = std::max(t.downloaded, ih.scrape_downloaded);
			}
		}
		t.status = updating ? "Updating…" : working ? "Working"
			: failed ? "Not working" : "Not contacted yet";
		list.push_back(t);
	}
	return list;
}


std::vector<PeerInfo>
Engine::Peers(const std::string& id) const
{
	std::vector<PeerInfo> list;
	auto it = fPrivate->handles.find(id);
	if (it == fPrivate->handles.end())
		return list;
	std::vector<lt::peer_info> peers;
	it->second.get_peer_info(peers);
	for (const lt::peer_info& p : peers) {
		PeerInfo info;
		std::ostringstream address;
		if (p.ip.address().is_v6())
			address << "[" << p.ip.address().to_string() << "]:" << p.ip.port();
		else
			address << p.ip.address().to_string() << ":" << p.ip.port();
		info.address = address.str();
		info.client = p.client;
		info.connection = (p.flags & lt::peer_info::utp_socket) ? "μTP" : "BT";
		// a subset of qBittorrent's flag letters (PeerInfo::determineFlags)
		std::string flags;
		if (p.flags & lt::peer_info::interesting)
			flags += (p.flags & lt::peer_info::remote_choked) ? "d " : "D ";
		if (p.flags & lt::peer_info::remote_interested)
			flags += (p.flags & lt::peer_info::choked) ? "u " : "U ";
		if (p.source & lt::peer_info::incoming)
			flags += "I ";
		if (p.flags & (lt::peer_info::rc4_encrypted | lt::peer_info::plaintext_encrypted))
			flags += "E ";
		if (p.flags & lt::peer_info::utp_socket)
			flags += "P ";
		if (p.source & lt::peer_info::pex)
			flags += "X ";
		if (p.source & lt::peer_info::dht)
			flags += "H ";
		if (p.source & lt::peer_info::lsd)
			flags += "L ";
		if (!flags.empty())
			flags.pop_back();
		info.flags = flags;
		info.progress = p.progress;
		info.downloadRate = p.payload_down_speed;
		info.uploadRate = p.payload_up_speed;
		info.downloaded = p.total_download;
		info.uploaded = p.total_upload;
		list.push_back(info);
	}
	return list;
}


std::vector<std::string>
Engine::WebSeeds(const std::string& id) const
{
	auto it = fPrivate->handles.find(id);
	if (it == fPrivate->handles.end())
		return {};
	std::set<std::string> seeds = it->second.url_seeds();
	return std::vector<std::string>(seeds.begin(), seeds.end());
}


std::vector<FileInfo>
Engine::Files(const std::string& id) const
{
	std::vector<FileInfo> list;
	auto it = fPrivate->handles.find(id);
	if (it == fPrivate->handles.end())
		return list;
	const lt::torrent_handle& h = it->second;
	std::shared_ptr<const lt::torrent_info> ti = h.torrent_file();
	if (!ti)
		return list;
	std::vector<int64_t> progress;
	h.file_progress(progress, lt::torrent_handle::piece_granularity);
	std::vector<lt::download_priority_t> priorities = h.get_file_priorities();
	const lt::file_storage& files = ti->files();
	for (lt::file_index_t i : files.file_range()) {
		if (files.pad_file_at(i))
			continue;
		FileInfo f;
		f.index = static_cast<int>(i);
		f.path = files.file_path(i);
		f.size = files.file_size(i);
		if (f.index < (int)progress.size() && f.size > 0)
			f.progress = (double)progress[f.index] / f.size;
		else if (f.size == 0)
			f.progress = 1;
		if (f.index < (int)priorities.size())
			f.priority = static_cast<uint8_t>(priorities[f.index]);
		list.push_back(f);
	}
	return list;
}


SessionStats
Engine::Stats() const
{
	SessionStats s;
	s.dhtNodes = fPrivate->dhtNodes;
	s.downloadedSession = fPrivate->received;
	s.uploadedSession = fPrivate->sent;
	s.downloadRate = fPrivate->downloadRate;
	s.uploadRate = fPrivate->uploadRate;
	return s;
}


int
Engine::ListenPort() const
{
	return fSession->listen_port();
}
