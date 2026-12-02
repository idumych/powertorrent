#VERSION: 1.3
# A test search plugin for release testing: 12 made-up results, no network.
# AUTHORS: core_test
import os, tempfile
from novaprinter import prettyPrinter


class dummy(object):
    url = 'http://dummy.example'
    name = 'Dummy & Co'
    supported_categories = {'all': '0', 'movies': '6', 'tv': '7'}

    def search(self, what, cat='all'):
        for i in range(12):
            prettyPrinter({'link': 'magnet:?xt=urn:btih:%040d' % i,
                           'name': 'Result %d %s %s' % (i, what, cat),
                           'size': '%d MiB' % (i * 300 + 50), 'seeds': i * 7, 'leech': '-1',
                           'engine_url': self.url,
                           'desc_link': 'http://dummy.example/%d' % i,
                           'pub_date': 1700000000})

    def download_torrent(self, info):
        fd, path = tempfile.mkstemp(suffix='.torrent')
        os.write(fd, info.encode())
        os.close(fd)
        print(path + ' ' + info)
