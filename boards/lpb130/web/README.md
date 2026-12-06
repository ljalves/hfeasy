# Module web pages (default "customized webpage" partition)

`hfeasy-webpage.bin` is the 8 KB web partition (0x180FC000) of a working HF-LPB130
module, exported with **Export module web pages** (`/webexport` on port 8080).
It holds the pages of the module web server: `/do_cmd.html`, `/index_cn.html`,
`/index_en.html`, `/status.html`.

Restore (for example when "Upgrade customized webpage" broke the web access and
only `/iweb.html` is still reachable):

1. Open `http://<module>/iweb.html`
2. In **Upgrade customized webpage**, choose `boards/lpb130/web/hfeasy-webpage.bin`
3. Once restored, the normal firmware upgrade can be done again.

Tested: restoring this file on a module whose web pages were broken worked.

sha256: `ec6fc280c96d619df3c16676ff25a627219c9f18c39e71c9cc5623ff074ce40c`

Note: the export button downloads a `.zip` (browsers may block a bare `.bin`);
unzip it to get `hfeasy-webpage.bin`.
