# Test plan: PowerTorrent

## Fixtures

- `album.torrent` and its data (`Sample album/`, three files): made on the host with a
  libtorrent `create_torrent` program from any folder; copy both into the test machine.
- `tests/fixtures/dummy.py`: a search plugin that returns 12 made-up results without the
  network. Copy it into the app's `nova3/engines/` folder in its settings folder
  (Haiku `~/config/settings/PowerTorrent`, V\OS the same, Linux `~/.config/cosmoe/PowerTorrent`)
  after the first start, which writes `nova3/`.

## Fresh state

Delete the PowerTorrent settings folder (paths above) before the first launch.

## Feature checks

### add-seed
Steps: start the app with `album.torrent` as argument; in the "Add torrent" window set
"Save at" to the folder holding `Sample album`, click "Add"; click the torrent's row.
PASS when: OCR of the window shows "Seeding" in the Status column (`{p}-screen.txt`).

### search
Steps: with `dummy.py` installed, open Tools ▸ Search…, type "debian", press Enter.
PASS when: OCR of the search window shows "Results (12)" (`{p}-search.txt`).
Needs Python 3.9+; where there is none (Renku arm64), mark it N/A with that reason.
