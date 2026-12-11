# PowerTorrent

![PowerTorrent: BitTorrent, the Haiku way. Screenshots of the search plugins, the main window on Linux, the search window and the main window on Haiku with a torrent downloading](docs/hero.png)

A BitTorrent client for Haiku, written for Haiku's own interface. Its window follows
[qBittorrent](https://www.qbittorrent.org): a sidebar that filters torrents by status
and category, the torrent list, and General, Trackers, Peers, HTTP sources and Content
tabs underneath. The BitTorrent work is done by
[libtorrent](https://www.libtorrent.org).

The same source builds for Haiku and Renku OS (`.hpkg`), VitruvianOS (V\OS, a BeOS-like
OS based on Linux; `.deb`) and other Linux systems through the Cosmoe library (AppImage).

PowerTorrent is not qBittorrent and isn't made by its developers. Its engine is new
code written on libtorrent; how it counts, saves and names things follows qBittorrent's
source (`src/base/bittorrent`), so both are licensed under the GNU GPL.

## Screenshots

![PowerTorrent on Haiku: a torrent downloading, with its progress and availability bars](docs/screenshots/haiku-main.png)
Haiku R1/beta6: a torrent downloading from a web seed, with the General tab's progress and
availability bars.

![The search plugins window on Haiku](docs/screenshots/haiku-plugins.png)
The search plugins window on Haiku, after Check for updates installed qBittorrent's plugins.

![The search window on Haiku](docs/screenshots/haiku-search.png)
The search window on Haiku, here with a test plugin that makes up its results.

![PowerTorrent on VitruvianOS](docs/screenshots/vos-main.png)
VitruvianOS 0.6.2: the Content tab.

![PowerTorrent on Linux](docs/screenshots/linux-main.png)
Linux (the AppImage, X11).

## Status

| Feature | State |
|---|---|
| Add .torrent files (File menu, Tracker, drag and drop), magnet links, info hashes and web links to .torrent files | done |
| Toolbar with icons, and qBittorrent's filter box: by name or save path, wildcards or regular expressions | done |
| Search engine: qBittorrent's search plugins (nova3), a tab per search, results filters (names only, seeds, size, text), download, description page, copy | done |
| Search plugins window: install from a file or a link, check for updates (installs and updates qBittorrent's official plugins), uninstall, enable, disable | done |
| Add window: save folder, category, start or not | done |
| Torrent list: 20 columns as in qBittorrent, sortable, shown/hidden from the heading's menu, remembered | done |
| Status filters (All, Downloading, Seeding, … Errored) and categories, with counts | done |
| Start, stop, remove (optionally with files), force recheck, open folder, set category | done |
| General, Trackers, Peers, HTTP sources and Content tabs; file priorities | done |
| Settings: save folder, port, UPnP / NAT-PMP, connection limits, speed limits, DHT, PeX, LSD, encryption | done |
| Torrents and their state kept across restarts (resume data) | done |
| Notification when a download completes | done |
| Deskbar tray item (Haiku; not yet on VitruvianOS) | done |
| RSS, torrent creator, tags, queueing, scheduler, Web UI | not yet |

## Searching

Searching works as in qBittorrent: with search plugins, Python files that ask one
site each. None come with PowerTorrent. In Search ▸ Search plugins…, Check for updates
installs qBittorrent's official plugins and updates them, as in qBittorrent; others
install from a file or a link, and qBittorrent's list of them is at
<https://plugins.qbittorrent.org>. Searching and plugins need Python 3.9 or later
(on Haiku: `pkgman install python3.10`). The scripts that run the plugins are
qBittorrent's `nova3` (BSD licence), kept in `data/nova3`.

Be sure to comply with your country's copyright laws when downloading torrents.

## What's different from qBittorrent

- Menus follow the Haiku guidelines: Settings, About and Quit are in the File menu,
  shortcuts use the Command key, labels are in sentence case.
- Search opens in a window of its own (Tools ▸ Search…) instead of a main-window tab.
- There is no queueing and no forced start, so the states "Queued" and "[F]" don't occur.
- Removing a torrent asks with three buttons (Cancel, Remove and delete files, Remove)
  instead of a dialog with a checkbox.
- Changing a setting applies at once; the window has Revert and Defaults buttons.

## Building

You need libtorrent-rasterbar (2.0 or 2.1) and Boost's headers.

    make            # Haiku: pkgman install libtorrent_rasterbar_devel boost1.91_devel
    make test       # host tests of the engine, on any system with libtorrent

On Linux, `make` builds against Cosmoe (`COSMOE_ROOT`, default `/usr`). Packages are
built by `packaging/` and the workflows in `.github/workflows`.

## Licence

GNU General Public License, version 2 or later. See [LICENSE](LICENSE).
