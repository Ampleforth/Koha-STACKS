# STACKS: Staff Toolkit for Automated Circulation, Koha and Shelving

> **Unofficial and experimental.** STACKS is an independent project. It is not part of the Koha project, and it is not affiliated with, endorsed by or supported by the Koha community, ByWater Solutions, FEIG or MK Solutions. Their names appear here only to say what STACKS works with. STACKS comes with no warranty (see the [license](LICENSE)): try it with test items and a test Koha before relying on it.

STACKS puts library RFID tools behind one FEIG reader or wand, and prints spine labels:

- **Retagger** rewrites older library tags (ITG 16, Tech Logic, 3M, the Danish data model and others) as ISO 28560-2, one item at a time, and plays a chime when each tag is done.
- **Inventory** pulls a shelf list from Koha once, then checks every scan against it. It shows what's missing, which items on the shelf need attention (withdrawn, lost, checked out, damaged, security off and so on), and which scanned items aren't in the report. At the end it saves the missing items, the problem items and every scan as CSV reports, and it can update each scanned item's Last seen date in Koha.
- **Shelf Order** pulls the call numbers for a run of shelves, then follows the wand along them and flags each item that's out of call number order, saying where it belongs.
- **Inspector** shows everything on a tag without changing it: the chip, its security and format bytes, every field of its library data and every byte of its memory.
- **Tag Writer** puts barcodes on new tags: scan an item's barcode, place its tag on the reader, and the barcode is written as ISO 28560-2 and checked. It can show each item's title from Koha first.
- **Staff Circ** makes the reader the RFID pad of Koha's staff interface, through ByWater Solutions' [Koha RFID plugin](https://github.com/bywatersolutions/koha-plugin-rfid). You check items in and out in Koha as usual; STACKS tells Koha which items are on the reader and turns their security on or off.
- **Spine Labels** prints spine labels from Koha: scan a batch of barcodes, let each branch's templates fill the labels from the catalogue, check them and print the batch. It is [Chiroprinter](https://github.com/Ampleforth/Chiroprinter), folded in.

It is a portable Windows x64 app built with Qt Quick, made to look and work like other Windows programs. A Linux build with a simulated reader and a made-up Koha report shows the whole interface without hardware or Koha.

![The start screen, with the Wand menu open](docs/screenshots/home.png)

## Finding your way around

The start screen sorts the tools into four menus, by the job at hand. Some tools are in more than one:

| Menu | Tools |
| --- | --- |
| Wand | Retagger, Inventory, Shelf Order |
| Circulation | Staff Circ, Tag Writer, Retagger |
| Cataloging | Spine Labels, Tag Writer, Inspector |
| Other | Inspector, Retagger, Tag Writer |

Inside a tool, the menus become tabs along the top, with a ribbon underneath, as in Word or Excel. The ribbon has the other tools on the same menu, the tool's own commands, the reader (**Connect** or **Disconnect**, **Test**, and its settings) and a button for each settings page that matters to the tool, such as **Koha settings**, **Print settings** or **ISO output**. Each opens on its own; **All settings** opens them together. **Menu**, or Alt+Left, goes back to the start screen, and Alt+1 to Alt+7 open the tools directly. F1 opens the help.

### Themes

**Settings → Appearance** chooses the colours. **Match Windows** (the default) follows Windows' light or dark mode, and there are a dozen other themes. **Create custom theme** lets you pick every colour yourself, starting from any theme, and shows it on the window as you go. STACKS darkens or lightens text and accents a little where they'd be hard to read.

A custom theme is saved as `theme.xml` in the data folder. To use it on other computers, **Export** it and **Import** it there, or copy `theme.xml` into their data folders. It's a short, readable file: a name, light or dark, and a colour for each part of the window.

![Making a custom theme, shown on the window as it's made](docs/screenshots/theme-editor.png)

## Inventory

**New inventory** asks what you're checking: a library, then one or more shelving locations from drop-downs filled from Koha's LOC list for that library, and optionally a collection, an item type and a call number range. STACKS pulls those items from Koha's REST API in one go, with their status, and keeps the report on disk. From then on every scan is checked against that report without asking Koha again, so scanning is instant and works offline.

![Inventory with a problem item just scanned](docs/screenshots/inventory.png)

| List | What's in it |
| --- | --- |
| Missing | Items Koha says should be on these shelves that haven't been scanned, in shelf order |
| Problems | Scanned items whose Koha status needs attention, items whose tag says on loan though Koha says they aren't checked out, and tags with no readable item ID |
| Not in report | Scanned items that aren't in this report, such as items from another location or library |
| Found | Scanned items that are in the report and in order |

Items that are checked out, lost, withdrawn, on order or at another library aren't expected on the shelf, so they are never listed as missing. **Settings → Inventory** chooses which statuses count as problems. Scans are saved as they happen, so STACKS can be closed and the inventory picked up later; ending an inventory keeps its files as the previous one.

The security check reads each tag's AFI as it's scanned. An item whose tag says on loan (the AFI in **Settings → ISO output**, or the common C2, DA, 9D and 91) while Koha says it isn't checked out is a problem: the security gates wouldn't stop it.

**Save reports**, which **End inventory** also offers, writes three CSV files into a folder, named after the date, library and location:

| Report | One row per |
| --- | --- |
| missing | item expected on the shelves and not scanned, with its Last seen date |
| problems | problem item or unreadable tag, with what's wrong |
| scanned | scan, oldest first: on the list, problem, not in the report or no item ID, with the tag's AFI and the Last seen update |

### Last seen in Koha

**Settings → Inventory → Update each scanned item's Last seen date in Koha** is off by default. When it's on, each item in the report that you scan gets its Koha Last seen date set to when it was scanned, through `PUT /api/v1/biblios/{biblio_id}/items/{item_id}` with only `last_seen_date` in the body (Koha 23.05 and later). That is the only change STACKS makes in Koha. Updates go one at a time, a second apart, while you carry on scanning, and are remembered with the inventory, so closing STACKS doesn't send any twice. The API key's staff user needs the `edit_items` permission as well as `catalogue`.

Koha's item update sets `extended_subfields` (the item's extra 952 subfields) to empty whenever it changes an item, so STACKS skips items that have any, and the scanned report lists them as skipped. If updates stop, because the key lacks the permission or the network is down, the inventory says why and **Try again** carries on.

![The New inventory form](docs/screenshots/new-inventory.png)

### Koha API key

Inventory and Shelf Order need a Koha API key for a staff user with the `catalogue` permission. Create one on the staff user's page under **More → Manage API keys**; Koha's `RESTOAuth2ClientCredentials` system preference must be on. In **Settings → Koha**, enter the staff interface's address (for example `https://koha-staff.example.org`), the client ID and the secret, then use **Save and test**. On Windows the secret is encrypted for the current Windows user.

Apart from the optional Last seen updates, STACKS only reads from Koha. It sends one request at a time, at least a second apart, pages through items by item number rather than by page offsets, and waits and retries when Koha or a firewall in front of it (such as Cloudflare) asks it to slow down. Code and status names come from a few short lists fetched before the pull rather than from Koha's `+strings` embed, which halves the time each page takes. A pull runs at roughly 500 items every 5 to 6 seconds, so a 25,000-item collection takes about 5 minutes.

## Shelf Order

**New shelf report** pulls the items and call numbers of the shelves you're checking, with the same choices as a new inventory. Shelf Order keeps its own report, apart from any inventory in progress. Then sweep the wand along the shelves: items in order tick, and an item out of place buzzes and says where it belongs, such as *between FIC BAKER and FIC CASTILLO*. Items not in the report are listed too, since they may belong on other shelves.

![Shelf Order with three items out of place](docs/screenshots/shelf-order.png)

Out of place means out of the longest run of scans that's already in call number order (Koha's call number sort key), so one book in the wrong spot is flagged rather than everything after it. Tags the wand reads in the same moment are taken in either order, and items with the same call number are in order whichever way round they stand. A book far ahead of its neighbours is flagged once the next item along shows it. Choose **Sweeping right to left** if call numbers go down the way you sweep, and start a **New sweep** for each run of shelves you scan in one go. **Save reports** writes the items out of place, those not in the report, and the whole sweep in scan order. Shelf Order writes nothing to tags or to Koha.

## Retagger

Place an item on the reader and Retagger reads the tag, decodes the item ID from its old layout (see the table), writes the same ID back in ISO 28560-2 format, reads the tag again to check it, and plays a chime. Tags that are already ISO, blank, locked or unreadable are listed with what went wrong and a different sound. Each tag is listed once: passing the wand over it again does nothing until you clear the list, though a tag that failed is tried again.

![Retagger session with converted, skipped and failed tags](docs/screenshots/session.png)

| Format | Where the item ID is | Notes |
| --- | --- | --- |
| Danish data model / ISO 28560-3 | Text in bytes 3–18 | Used in the Nordic countries, Germany and elsewhere. Byte 0 holds the version and type of usage, then parts in the item and this part's number; a CRC in bytes 19–20 and the owner library (country and code) after it. Both nibble orders of byte 0 and blocks stored back to front are accepted; the CRC decides. Patron cards are left alone. Based on the Danish Standards [RFID data model for libraries](https://bibliotekutvikling.no/content/uploads/2024/11/dansk_rfid_datamodel.pdf) |
| 3M alphanumeric | Text in bytes 4–19 | Byte 0 is 04, byte 1 the item's place in its set, byte 3 the item type; a branch and library number follow. AFI D7 is secured and DA checked out. As documented by [Biblio::RFID::RFID501](https://metacpan.org/pod/Biblio::RFID::RFID501) |
| ITG 16 | ASCII in bytes 4–19 | Byte 0 is a header; 00, 10 and 16 are accepted by default |
| Tech Logic Item | A binary number in bytes 12–19; bytes 0–11 are empty | "6.5 byte" or word-swapped "7 byte" layout, optionally with the last character in the low 6 bits |
| Plain text | Letters and digits from byte 0, ended by a zero byte | Some systems write the barcode as text. Only IDs that match the barcode rules count |
| ISO 28560-2 (written) | Primary item identifier, ISO/IEC 15962 compaction | DSFID 06, optional owner institution (ISIL), configurable AFI, nothing locked |

Each format can be turned off in **Settings → Tag formats**, for instance to leave ISO 28560-3 tags as they are. Formats from vendors that haven't published them (Checkpoint and others) aren't supported; a few tags saved with **Inspector** are enough to add one.

Barcode rules (length, optional prefix and the mod-10 library check digit) decide which decoded IDs are written. When a Tech Logic tag could be read more than one way, Automatic layout picks the reading that matches the rules and refuses to guess when several do. Inventory reads tags with the same rules.

Writes are ordered so a tag lifted part way through never passes as finished: data blocks from the highest down to block 0, then the AFI, then DSFID 06. Put the item back and Retagger finishes the conversion.

Some library systems lock the blocks that hold their item ID. If those blocks lie past the end of the new ISO data, Retagger leaves them as they are: the ISO data ends with a zero byte, and readers stop there. A lock where the new data has to go means the tag needs replacing. Older NXP ICODE SLI chips also refuse writes sent with the ISO option flag set, so the reader's ISO 15693 write option (CFG4 in FEIG's ISOStart+) must be automatic or 0. Retagger checks that setting when such a tag refuses a write, and Inspector shows it.

![Tag format settings](docs/screenshots/tag-formats.png)

## Inspector

Place a tag on the reader and Inspector reads all of it, writing nothing:

- **Tag**: the UID, the chip's maker and type (NXP ICODE and TI Tag-it families are named), the DSFID and AFI bytes with what they mean, the memory size, which blocks are locked or can't be read, and the reader's ISO 15693 write option.
- **Format**: the layout Retagger and Inventory see, field by field, with the bytes each field comes from: every ISO 28560-2 data element and its compaction, the Danish data model's version, type of usage, parts, CRC and owner library, 3M's item type, set, branch and library, and so on. For a layout STACKS doesn't know, it lists any readable text in the data.
- **Memory**: every block in hex and as text, with lock state.

Each tag is read when it's placed on the reader; **Read again** (F5) reads the tags on it once more. **Copy** puts one tag's details on the clipboard as text, and **Save all** (Ctrl+E) writes every tag read this session to a text file, which is the easiest way to share a tag from an unsupported system.

![Inspector showing a Danish data model tag](docs/screenshots/inspector.png)

## Tag Writer

Scan an item's barcode (a USB barcode scanner works) or type it, then place the item's tag on the reader. Tag Writer writes the barcode in ISO 28560-2 format with DSFID 06 and the AFI for items in the library, reads the tag back to check it, and plays a chime. Each barcode goes on one tag: the next tag waits for the next barcode, and the tag just written is left alone until it's lifted.

- Barcodes must pass the barcode rules in **Settings → Tag formats** (length, prefix, check digit). The owner institution from **Settings → ISO output** is written with them.
- A blank tag is written straight away. A tag that already holds data, such as another barcode or an older format, is left as it is and shown, with **Overwrite** to replace it.
- Tag Writer only writes while a single tag is on the reader, so a barcode can't land on the wrong item in a stack.
- **Look up items in Koha** shows each barcode's title and call number before its tag is written, and warns when Koha doesn't know the barcode or has it as withdrawn, lost or checked out. It's off by default, because many libraries tag items before they're catalogued; the tag is written either way. It uses the Koha connection in **Settings → Koha** and only reads.

Every tag written is listed with what it held before and saved in `tag-writer-log.csv`; **Save results** exports the list.

![Tag Writer about to overwrite a tag that holds an older barcode](docs/screenshots/tag-writer.png)

## Staff Circ

Staff Circ lets Koha's staff interface use the reader as its RFID pad, through ByWater Solutions' [Koha RFID plugin](https://github.com/bywatersolutions/koha-plugin-rfid) (tested with version 0.10.1, for Koha 25.11 and later). The work happens in Koha: on Check out and Check in, the plugin reads the barcodes of the items on the reader, enters them for you, and asks STACKS to turn each item's security off as it's checked out and on as it's checked in.

- **Setting it up**: install the plugin in Koha (**Administration → Plugins**). Open Staff Circ in STACKS, then open Check out or Check in in Koha, or reload it. The first time, STACKS asks whether the Koha site may use the reader: **Allow** it, and reload the page. The Koha address in **Settings → Koha** is allowed without asking. Browsers may also ask whether the site may reach devices on the local network; allow that too.
- **How it connects**: the plugin looks for a local RFID service on the staff computer. STACKS answers as MK Solutions' StaffStation does, on `127.0.0.1` port 4039, so Koha needs no other setting. It answers only programs on the same computer, and only pages from sites you allowed. Close any other RFID staff program first, since only one can use the port.
- **Security**: checking in sets the AFI for items in the library and checking out the AFI for items on loan (**Settings → ISO output**). Tags that still use 3M's values (D7 and DA) keep them, and an item with several tags, such as a case and its disc, changes on all of them.
- **On the reader** lists each item on the reader with its format and security. With a Koha API key in **Settings → Koha**, it also shows whether Koha really checked the item out or in: STACKS asks Koha's REST API a couple of seconds after each change. The plugin turns security off before Koha checks an item out, and checks items out even when their security didn't change, so **Not checked out** (with a sound) points at an item with no security that isn't on loan.
- **Manual security toggle** opens a window for turning security on or off by hand, without checking anything in or out. Koha can't see the reader while the window is open, and items placed on it meanwhile stay hidden from Koha until they're lifted off.
- **Rewrite older tags** is off by default. When it's on, Staff Circ rewrites ITG 16, Tech Logic, 3M, Danish and plain-text tags as ISO 28560-2 as soon as it reads them, before Koha sees their barcodes, and logs them in `retag-log.csv`. Their security stays as it was until Koha changes it.

Nothing about what was checked in or out is kept: the list shows only what's on the reader now.

![Staff Circ with three items just checked out in Koha](docs/screenshots/staff-circ.png)

## Spine Labels

Spine Labels prints spine labels for catalogers, one label per page, on any Windows printer. It needs no reader. It looks items up through the same Koha API key as the other tools (**Settings → Koha**, with the `catalogue` permission); **Settings → Label lookup** can use SIP2 instead, for older systems.

1. **Branches**: add each branch by the exact library code Koha gives as an item's home library. Spine Labels offers only that branch's templates for its items.
2. **Templates**: each branch has as many templates as it needs. A template lays out the label line by line from fixed text, Koha fields (call number, title, author and author cutter, collection, item type, location, series, volume, year, Accelerated Reader data and others) and custom keys such as `MARC.521.a`, each with its font, size, weight, capitalisation, prefix and trimming. Matching rules on item type, location, collection or any field decide which items a template is offered for: **Match any (OR)** or **Match all (AND)**. The preview colours each line as in the builder and flags text that won't fit.
3. **Scan**: scan barcodes into a batch (a scanner that sends Enter after each barcode works). **Auto-Query** looks each one up as it arrives; each item gets the matching template of its branch, and you can pick another.
4. **Review labels** shows each label at its real proportions, for last edits, and **Print** sends the batch to the printer in scan order.

**Settings → Print settings** chooses the printer, the units, the label size new templates start from (1.25 × 1 inch by default) and whether the printer's margins or STACKS's own are used. **Settings → Title words** lists the words **First word of title** skips, such as *a*, *an* and *the*.

**Export templates** saves chosen branches, their templates and the skipped title words as a JSON file for other computers; credentials, Koha settings and printer settings stay behind. **Import templates** takes those files, and Chiroprinter's, and shows what's new or changed before anything is overwritten. Branches and templates are kept in `spine-labels.json` in the data folder; the SIP password, if any, in Windows Credential Manager.

![Spine label templates for a branch, with a sample label](docs/screenshots/spine-labels.png)

![Building a template, with each line in its own colour](docs/screenshots/template-builder.png)

## Windows

1. Install FEIG's USB driver for HF readers (`setup_feigidusb`, version 3.26 or later).
2. Extract the STACKS ZIP anywhere, a USB drive included.
3. Copy the 64-bit `feusb.dll` (version 6 or later) from FEIG's driver package next to `STACKS.exe`. It is FEIG's file and is not included.
4. Close other software that uses the reader, then open `STACKS.exe` and any tool that uses it. **Test** in the ribbon shows the reader's firmware.

The reader connects when a tool opens and is released on the start screen, so other programs can use it in between. Try a few known items in Retagger with **Write ISO data to tags** turned off first: each tag is listed with the ID Retagger would write, and nothing changes. `STACKS demo (no reader or Koha).cmd` opens the simulated reader and a made-up Koha report.

Settings, `retag-log.csv` (every tag Retagger and Staff Circ rewrote), `tag-writer-log.csv` (every tag Tag Writer wrote), the inventory in progress, `spine-labels.json` and any custom `theme.xml` live in `%LOCALAPPDATA%\STACKS`; **Data folder** in the ribbon opens it. STACKS used to be called GIFT and, before that, Tag Magic: the first time it opens, it copies everything from `%LOCALAPPDATA%\GIFT` or `%LOCALAPPDATA%\TagMagic` (or from Wanddex 0.3 or Retagger 0.2) and leaves the old folder as it was. Chiroprinter's settings aren't brought across; export its templates there and import them into Spine Labels. **Log reader communication** adds `reader-communication.log` with every frame sent to and received from the reader.

Supported readers are FEIG HF readers that speak the ISO host protocol: USB readers such as the ID MR103 and ID ISC.MR102 through FEIG's driver, and network readers such as the ID ISC.PRH200 wand over Wi-Fi or LAN. STACKS tries bus addresses FF and 00 and both FEIG frame styles, and uses the one the reader answers; **Test** saves every attempt in `connection-test.txt` next to `STACKS.exe`.

### About and updates

**Settings → About** shows the version and the full GPLv3 license, with a **Check for updates** button. On launch, STACKS also checks the latest public GitHub release and offers a link when it is newer; it sends nothing but the request itself. The **More Info** link opens the project on GitHub.

### PRH200 wands

1. Put the wand in ISO Host Mode with FEIG's ISOStart. In Scan, Buffered Read or Notification mode it collects tags on its own and refuses STACKS's commands; the Reader panel says so.
2. Find its IP address, for example with FEIG's Reader Discovery Tool, and make sure no other software is connected to it.
3. In **Reader settings**, choose **FEIG network reader**, enter the address and port (usually 10001), save, and use **Test**.

For Retagger, hold the wand on the tag until the chime; writing takes a moment longer than reading. If the wand slips off part way, put it back on the same tag and Retagger finishes the conversion. For Inventory, sweep it along the shelf: each tag is read once, and repeats are ignored.

## Build

Linux, with Qt 6.5 or later (`qt6-base qt6-declarative qt6-svg`):

```bash
bin/test     # build and run the tests
bin/demo     # open STACKS with the simulated reader and a made-up Koha report
```

The simulated reader answers the same FEIG protocol frames as a real one, so the preview and the tests exercise the real reader code. In Retagger and Inspector, **Ctrl+1** to **Ctrl+9** place fictional tags on it; in Inventory, **Ctrl+1** to **Ctrl+5** scan an item on the list, a problem item, an item not in the report, a blank tag and an item whose tag says on loan; in Shelf Order, **Ctrl+1** to **Ctrl+4** scan the next item along, one out of place, one not in the report and a blank tag; in Staff Circ, **Ctrl+1** to **Ctrl+3** place an ISO, ITG 16 or 3M tag, and **Ctrl+4** and **Ctrl+5** check everything on the reader out or in as Koha would. **Ctrl+0** takes them away. The demo keeps its inventory and shelf report in `inventory-demo` and `shelf-order-demo`, apart from real ones, and pretends to update Last seen. The tests run the Koha client against a small fake Koha server on a local port.

Windows, with Qt 6.8 for MSVC 2022, the Visual Studio C++ Build Tools and CMake, from a developer prompt with Qt's `bin` on `PATH`:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
./bin/package-windows.ps1
```

The packaging script bundles the Qt and MSVC runtimes and Qt's Schannel TLS plugin for HTTPS, checks the executable is x64, smoke-tests the portable folder and writes `dist/STACKS-<version>-Windows-x64.zip`. Add `-FeusbDll path\to\feusb.dll` to include FEIG's DLL in a package for your own use. The GitHub Actions workflow builds and tests on Linux and Windows and uploads the ZIP.

## License

STACKS is licensed under the GNU General Public License version 3. See [LICENSE](LICENSE) and [THIRD-PARTY-NOTICES](THIRD-PARTY-NOTICES).
