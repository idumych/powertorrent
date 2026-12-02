// Copyright 2026, the PowerTorrent contributors.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Follows qBittorrent's SearchPluginManager, SearchHandler and
// SearchDownloadHandler: python3 -I nova2.py <plugins> <category> <query>.
#include "Search.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <map>
#include <regex>
#include <sstream>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

const char* const kSearchCategories[] = {"all", "anime", "books", "games", "movies",
	"music", "pictures", "software", "tv"};
const char* const kSearchCategoryLabels[] = {"All categories", "Anime", "Books",
	"Games", "Movies", "Music", "Pictures", "Software", "TV shows"};
const int kSearchCategoryCount = 9;


// Start argv with stdout on a pipe (stderr too if wanted); its own process group,
// so Stop() also ends the worker processes nova2.py starts. Returns the pid.
static pid_t
Spawn(const std::vector<std::string>& args, int* outFd, bool withStderr)
{
	int fds[2];
	if (pipe(fds) != 0)
		return -1;
	pid_t pid = fork();
	if (pid < 0) {
		close(fds[0]);
		close(fds[1]);
		return -1;
	}
	if (pid == 0) {
		setpgid(0, 0);
		dup2(fds[1], STDOUT_FILENO);
		int null = open("/dev/null", O_RDWR);
		dup2(null, STDIN_FILENO);
		dup2(withStderr ? fds[1] : null, STDERR_FILENO);
		close(fds[0]);
		close(fds[1]);
		std::vector<char*> argv;
		for (const std::string& a : args)
			argv.push_back(const_cast<char*>(a.c_str()));
		argv.push_back(nullptr);
		execvp(argv[0], argv.data());
		_exit(127);
	}
	close(fds[1]);
	*outFd = fds[0];
	return pid;
}


// run to the end and collect stdout (and stderr); the exit status, -1 if it didn't run
static int
Run(const std::vector<std::string>& args, std::string& output, bool withStderr = false)
{
	int fd;
	pid_t pid = Spawn(args, &fd, withStderr);
	if (pid < 0)
		return -1;
	char buffer[4096];
	ssize_t n;
	while ((n = read(fd, buffer, sizeof(buffer))) > 0 || (n < 0 && errno == EINTR))
		if (n > 0)
			output.append(buffer, n);
	close(fd);
	int status = 0;
	while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
		;
	return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}


static std::string
Trim(const std::string& s)
{
	size_t a = s.find_first_not_of(" \t\r\n");
	size_t b = s.find_last_not_of(" \t\r\n");
	return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}


static std::string
Unescape(std::string s)
{
	static const std::pair<const char*, const char*> entities[] = {{"&lt;", "<"},
		{"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}, {"&amp;", "&"}};
	for (const auto& [from, to] : entities) {
		for (size_t at = 0; (at = s.find(from, at)) != std::string::npos; at += strlen(to))
			s.replace(at, strlen(from), to);
	}
	return s;
}


SearchEngine::SearchEngine(const std::string& novaDir)
	:
	SearchEngine(novaDir, FindPython())
{
}


SearchEngine::SearchEngine(const std::string& novaDir, const std::string& python)
	:
	fDir(novaDir),
	fPython(python)
{
	mkdir((fDir + "/engines").c_str(), 0755);
	// nova2.py imports engines as a package
	std::ofstream((fDir + "/engines/__init__.py").c_str(), std::ios::app);
}


std::string
SearchEngine::FindPython()
{
	// nova3 needs Python 3.9 or later
	for (const char* name : {"python3", "python3.13", "python3.12", "python3.11",
			"python3.10", "python3.9"}) {
		std::string version;
		if (Run({name, "-c", "import sys; print(sys.version_info >= (3, 9))"}, version) == 0
			&& Trim(version) == "True")
			return name;
	}
	return "";
}


bool
SearchEngine::ParseResult(const std::string& line, SearchResult& r)
{
	// link|name|size|seeds|leech|engine_url[|desc_link[|pub_date]]
	std::vector<std::string> parts;
	std::stringstream stream(line);
	std::string part;
	while (std::getline(stream, part, '|'))
		parts.push_back(Trim(part));
	if (parts.size() < 6 || parts[0].empty())
		return false;
	auto number = [](const std::string& s) -> int64_t {
		char* end;
		long long v = strtoll(s.c_str(), &end, 10);
		return (end == s.c_str() || *end != '\0' || v < 0) ? -1 : v;
	};
	r = SearchResult();
	r.link = parts[0];
	r.name = parts[1];
	r.size = number(parts[2]);
	r.seeds = number(parts[3]);
	r.leechers = number(parts[4]);
	r.engineUrl = parts[5];
	if (parts.size() > 6)
		r.descLink = parts[6];
	if (parts.size() > 7)
		r.pubDate = std::max<int64_t>(number(parts[7]), 0);
	return true;
}


std::vector<SearchPlugin>
SearchEngine::Plugins(std::string* error) const
{
	std::vector<SearchPlugin> plugins;
	std::string xml;
	if (fPython.empty() || Run({fPython, "-I", fDir + "/nova2.py", "--capabilities"}, xml) != 0) {
		if (error != nullptr)
			*error = fPython.empty() ? "Python 3.9 or later is needed for searching."
				: "The search plugins could not be listed.";
		return plugins;
	}
	for (char& c : xml)
		if (c == '\n' || c == '\r')
			c = ' ';
	static const std::regex engine("<([A-Za-z0-9_]+)>\\s*<name>([^<]*)</name>\\s*"
		"<url>([^<]*)</url>\\s*<categories>([^<]*)</categories>");
	static const std::regex emptyCategories("<([A-Za-z0-9_]+)>\\s*<name>([^<]*)</name>\\s*"
		"<url>([^<]*)</url>\\s*<categories\\s*/>");
	for (const std::regex* pattern : {&engine, &emptyCategories}) {
		for (std::sregex_iterator it(xml.begin(), xml.end(), *pattern), end; it != end; ++it) {
			SearchPlugin p;
			p.id = (*it)[1];
			p.name = Unescape((*it)[2]);
			p.url = Unescape((*it)[3]);
			if (it->size() > 4) {
				std::stringstream words((*it)[4].str());
				for (std::string w; words >> w;)
					p.categories.push_back(w);
			}
			// "# VERSION: 1.2" near the top of the plugin
			std::ifstream file(fDir + "/engines/" + p.id + ".py");
			std::string line;
			for (int i = 0; i < 10 && std::getline(file, line); i++) {
				line = line.empty() || line[0] != '#' ? "" : Trim(line.substr(1));
				if (line.compare(0, 8, "VERSION:") == 0) {
					p.version = Trim(line.substr(8));
					break;
				}
			}
			plugins.push_back(p);
		}
	}
	return plugins;
}


std::string
SearchEngine::Install(const std::string& source) const
{
	std::string name = source.substr(source.find_last_of('/') + 1);
	name = name.substr(0, name.find_first_of("?#"));
	static const std::regex valid("[A-Za-z0-9_]+\\.py");
	if (!std::regex_match(name, valid))
		return "A search plugin is a Python file whose name has only letters, digits "
			"and underscores, such as “example.py”.";

	std::string path = source;
	bool web = source.compare(0, 7, "http://") == 0 || source.compare(0, 8, "https://") == 0;
	if (web) {
		std::string error;
		path = Download("", source, &error);
		if (path.empty())
			return error;
	}
	std::ifstream in(path, std::ios::binary);
	if (!in)
		return "The plugin file could not be read.";
	std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	if (web)
		::remove(path.c_str());
	if (data.find("def search") == std::string::npos)
		return "This is not a search plugin: it has no search function.";

	// an installed plugin of this name steps aside until the new one is known to work
	std::string target = fDir + "/engines/" + name, backup = target + ".old";
	bool replacing = rename(target.c_str(), backup.c_str()) == 0;
	auto restore = [&]() {
		::remove(target.c_str());
		if (replacing)
			rename(backup.c_str(), target.c_str());
	};
	std::ofstream out(target, std::ios::binary | std::ios::trunc);
	out.write(data.data(), data.size());
	out.close();
	if (!out) {
		restore();
		return "The plugin could not be saved.";
	}

	// it must import, or nova2.py silently leaves it out
	std::string id = name.substr(0, name.size() - 3);
	std::string output;
	Run({fPython, "-I", fDir + "/nova2.py", "--capabilities", "--names"}, output);
	std::stringstream names(Trim(output));
	for (std::string n; std::getline(names, n, ',');) {
		if (n == id) {
			::remove(backup.c_str());
			return "";
		}
	}
	restore();
	return "The plugin doesn't work with this version of the search engine and was "
		"not installed.";
}


const char* const kOfficialPlugins
	= "https://raw.githubusercontent.com/qbittorrent/search-plugins/master/nova3/engines/";


// true if version a ("4.15") is newer than b
static bool
Newer(const std::string& a, const std::string& b)
{
	std::stringstream x(a), y(b);
	std::string p, q;
	for (;;) {
		bool more = (bool)std::getline(x, p, '.'), moreB = (bool)std::getline(y, q, '.');
		if (!more && !moreB)
			return false;
		long m = more ? atol(p.c_str()) : 0, n = moreB ? atol(q.c_str()) : 0;
		if (m != n)
			return m > n;
	}
}


std::string
SearchEngine::Update(const std::string& base, std::vector<std::string>* changed) const
{
	std::string error;
	std::string path = Download("", base + "versions.txt", &error);
	if (path.empty()) {
		return fPython.empty() ? error
			: "The list of plugins could not be downloaded from " + base + ".";
	}
	std::ifstream in(path);
	std::string list((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	::remove(path.c_str());

	std::map<std::string, std::string> installed;
	for (const SearchPlugin& p : Plugins())
		installed[p.id] = p.version;
	std::string errors;
	static const std::regex entry("^\\s*([A-Za-z0-9_]+)\\s*:\\s*([0-9.]+)\\s*$");
	std::stringstream lines(list);
	for (std::string line; std::getline(lines, line);) {
		std::smatch m;
		if (!std::regex_match(line, m, entry))
			continue;
		auto it = installed.find(m[1]);
		if (it != installed.end() && !Newer(m[2], it->second))
			continue;
		std::string e = Install(base + m[1].str() + ".py");
		if (e.empty())
			changed->push_back(m[1]);
		else
			errors += m[1].str() + ": " + e + "\n";
	}
	return errors;
}


std::string
SearchEngine::Uninstall(const std::string& id) const
{
	if (id.find('/') != std::string::npos || id.empty())
		return "No such plugin.";
	std::string base = fDir + "/engines/" + id;
	if (::remove((base + ".py").c_str()) != 0)
		return "The plugin could not be removed.";
	::remove((base + ".pyc").c_str());
	return "";
}


std::string
SearchEngine::Download(const std::string& plugin, const std::string& url,
	std::string* error) const
{
	std::string output;
	int status;
	// nova3 sets no timeout: a server that accepts and never answers would block forever
	std::string timeout = "import socket, sys; socket.setdefaulttimeout(60); "
		"sys.path.insert(0, sys.argv[1]); ";
	if (!plugin.empty()) {
		status = Run({fPython, "-I", "-c", timeout + "import runpy; "
			"sys.argv = [sys.argv[1] + '/nova2dl.py'] + sys.argv[2:]; "
			"runpy.run_path(sys.argv[0], run_name='__main__')",
			fDir, plugin, url}, output);
	} else {
		status = Run({fPython, "-I", "-c", timeout + "from helpers import download_file; "
			"print(download_file(sys.argv[2]))", fDir, url}, output, true);
	}
	// "<path> <url>" on success
	output = Trim(output);
	size_t space = output.find(' ');
	std::string path = output.substr(0, space);
	struct stat st;
	if (status == 0 && space != std::string::npos && stat(path.c_str(), &st) == 0)
		return path;
	if (error != nullptr) {
		*error = fPython.empty() ? "Python 3.9 or later is needed to download this."
			: "The torrent file could not be downloaded from " + url + ".";
	}
	return "";
}


SearchJob::SearchJob(const SearchEngine& engine, const std::vector<std::string>& plugins,
	const std::string& category, const std::string& query)
{
	std::string list;
	for (const std::string& p : plugins)
		list += (list.empty() ? "" : ",") + p;
	if (!engine.Available() || list.empty()) {
		fFailed = true;
		return;
	}
	std::vector<std::string> args = {engine.Python(), "-I", engine.Dir() + "/nova2.py",
		list, category};
	std::stringstream words(query);
	for (std::string w; words >> w;)
		args.push_back(w);
	int fd;
	fPid = Spawn(args, &fd, false);
	if (fPid < 0) {
		fFailed = true;
		return;
	}
	fRunning = true;
	fReader = std::thread(&SearchJob::_Read, this, fd);
}


SearchJob::~SearchJob()
{
	Stop();
	if (fReader.joinable())
		fReader.join();
}


void
SearchJob::Stop()
{
	if (fRunning && fPid > 0 && !fStopped.exchange(true))
		kill(-fPid, SIGTERM);
}


void
SearchJob::_Read(int fd)
{
	std::string pending;
	char buffer[8192];
	ssize_t n;
	while ((n = read(fd, buffer, sizeof(buffer))) > 0 || (n < 0 && errno == EINTR)) {
		if (n <= 0)
			continue;
		pending.append(buffer, n);
		std::vector<SearchResult> results;
		size_t start = 0, end;
		while ((end = pending.find('\n', start)) != std::string::npos) {
			SearchResult r;
			if (SearchEngine::ParseResult(pending.substr(start, end - start), r))
				results.push_back(r);
			start = end + 1;
		}
		pending.erase(0, start);
		if (!results.empty()) {
			std::lock_guard<std::mutex> lock(fLock);
			fNew.insert(fNew.end(), results.begin(), results.end());
		}
	}
	close(fd);
	int status = 0;
	while (waitpid(fPid, &status, 0) < 0 && errno == EINTR)
		;
	if (!fStopped && (!WIFEXITED(status) || WEXITSTATUS(status) != 0))
		fFailed = true;
	fRunning = false;
}


std::vector<SearchResult>
SearchJob::Take()
{
	std::lock_guard<std::mutex> lock(fLock);
	std::vector<SearchResult> taken;
	taken.swap(fNew);
	return taken;
}
