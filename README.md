# STACKS: Staff Toolkit for Automated Circulation, Koha and Self Check Out

> **Unofficial and experimental.** STACKS is an independent project. It is not part of the Koha project, and it is not affiliated with, endorsed by or supported by the Koha community, ByWater Solutions, FEIG or MK Solutions. Their names appear here only to say what STACKS works with. STACKS comes with no warranty (see the [license](LICENSE)): try it with test items and a test Koha before relying on it.

STACKS puts library RFID tools behind one FEIG reader or wand, prints spine labels, and runs a self-checkout kiosk:

- **Staff Circ** makes the reader the RFID pad of Koha's staff interface, through ByWater Solutions' [Koha RFID plugin](https://github.com/bywatersolutions/koha-plugin-rfid). You check items in and out in Koha as usual; STACKS tells Koha which items are on the reader and turns their security on or off.
- **Tag Writer** puts barcodes on new tags: scan an item's barcode, place its tag on the reader, and the barcode is written as ISO 28560-2 and checked. It can show each item's title from Koha first.
- **Retagger** rewrites older library tags (ITG 16, Tech Logic, 3M, the Danish data model and others) as ISO 28560-2, one item at a time, and plays a chime when each tag is done.
- **Spine Labels** prints spine labels from Koha: scan a batch of barcodes, let each branch's templates fill the labels from the catalogue, check them and print the batch. It is [Chiroprinter](https://github.com/Ampleforth/Chiroprinter), folded in.
- **Inspector** shows everything on a tag without changing it: the chip, its security and format bytes, every field of its library data and every byte of its memory.
- **Inventory** pulls a shelf list from Koha once, then checks every scan against it: what's missing, which items on the shelf need attention, and which scanned items aren't in the report. It saves CSV reports, and can update each scanned item's Last seen date in Koha.
- **Shelf Order** pulls the call numbers for a run of shelves, then follows the wand along them and flags each item that's out of call number order, saying where it belongs.
- **Self Check** turns the computer and its reader into a self-checkout kiosk: patrons sign in with their card and PIN, check items out on the reader or with a barcode scanner, see and renew their loans, and take a printed or emailed receipt, all through Koha's SIP2 server. **Kiosk Mode** fills the screen and locks the computer down until staff leave with the exit keys and staff PIN. Between patrons it shows the library's upcoming events, and a slideshow screensaver; **Kiosk Stats** reports what the kiosk did.

**STACKS no longer needs a Koha API key.** Since version 1.3, librarians sign in to Koha from STACKS with their own staff accounts: see [Setting up Koha](#setting-up-koha). Self Check still uses its own SIP2 account.

It is a portable Windows x64 app built with Qt Quick. A Linux build with a simulated reader and a made-up Koha report shows the whole interface without hardware or Koha.

![The start screen, with the Circulation menu open](docs/screenshots/home.png)

## Contents

- [Finding your way around](#finding-your-way-around)
- [Setup](#setup): [Install on Windows](#install-on-windows), [USB readers and feusb.dll](#usb-readers-and-feusbdll), [PRH200 wands](#prh200-wands), [Setting up Koha](#setting-up-koha)
- Modules: [Staff Circ](#staff-circ), [Tag Writer](#tag-writer), [Retagger](#retagger), [Spine Labels](#spine-labels), [Inspector](#inspector), [Inventory](#inventory), [Shelf Order](#shelf-order), [Self Check](#self-check)
- [Security](#security), [About and updates](#about-and-updates), [Themes](#themes), [Build](#build), [License](#license)

## Finding your way around

The start screen sorts the modules into five menus, by the job at hand. Some modules are in more than one:

| Menu | Modules |
| --- | --- |
| Circulation | Staff Circ, Tag Writer, Retagger |
| Cataloging | Spine Labels, Tag Writer, Inspector |
| Wand | Retagger, Inventory, Shelf Order |
| Other | Inspector, Retagger, Tag Writer |
| Self Check | Self Check Settings, Start Kiosk Mode, Kiosk Stats |

Inside a module, the menus become tabs along the top, with a ribbon underneath, as in Word or Excel. The ribbon has the other modules on the same menu, the module's own commands, the reader (**Connect** or **Disconnect**, **Test**, and its settings) and a button for each setting the module uses, such as **Koha settings**, **Print settings** or **ISO output**. Each opens in its own window; **All settings** opens them together. **Menu**, or Alt+Left, goes back to the start screen, Alt+1 to Alt+7 open the modules directly, and every window closes with the X at its top right.

**Help** (F1) has a page for each module and each part of the setup, with links between them. F11 switches between full screen and a window.

## Setup

### Install on Windows

1. Extract the STACKS ZIP anywhere, a USB drive included.
2. Set up the reader: [USB readers and feusb.dll](#usb-readers-and-feusbdll) or [PRH200 wands](#prh200-wands).
3. For the modules that use Koha, [set up Koha](#setting-up-koha).
4. Open `STACKS.exe`. `STACKS demo (no reader or Koha).cmd` opens it with the simulated reader and a made-up Koha report instead.

STACKS isn't code-signed yet, so Windows 11's **Smart App Control** may block it. Smart App Control can't allow a single program: turn it off in **Windows Security → App & browser control → Smart App Control settings**. Up-to-date Windows 11 can turn it back on there later; older versions can't without reinstalling Windows. On a computer your IT department manages, ask them.

The reader connects when a module opens and is released on the start screen, so other programs can use it in between.

Settings, `retag-log.csv` (every tag Retagger and Staff Circ rewrote), `tag-writer-log.csv` (every tag Tag Writer wrote), the inventory in progress, `spine-labels.json` and any custom `theme.xml` live in `%LOCALAPPDATA%\STACKS`; **Data folder** in the ribbon opens it. STACKS used to be called GIFT and, before that, Tag Magic: the first time it opens, it copies everything from `%LOCALAPPDATA%\GIFT` or `%LOCALAPPDATA%\TagMagic` (or from Wanddex 0.3 or Retagger 0.2) and leaves the old folder as it was. Chiroprinter's settings aren't brought across; export its templates there and import them into Spine Labels.

### USB readers and feusb.dll

USB readers such as the ID MR103, ID ISC.MR101 and ID ISC.MR102 talk to STACKS through FEIG's USB driver and its `feusb.dll`. The DLL is FEIG's file and is not included, so each computer needs its own copy next to `STACKS.exe`.

1. Download **FEIG ID USB Driver for Windows 10/11** (version 3.26 or later) from the HF Readers / UHF Readers section of [FEIG's drivers page](https://www.feig.de/en/drivers/), or directly as [setup_feigidusb_v3.26.0_win10_build2020120901.zip](https://www.feig.de/wp-content/uploads/setup_feigidusb_v3.26.0_win10_build2020120901.zip). Unzip it and run the `setup_feigidusb` installer in it.
2. From the same unzipped folder, copy the 64-bit DLL, `feusb.dll\feusb.dll x64\feusb.dll` (version 6 or later), next to `STACKS.exe`.
3. Plug in the reader and close other software that uses it, such as the returns machine software, QuickConnect or ISOStart: only one program can open a reader at a time.
4. In **Reader settings**, choose **FEIG USB reader** and save. Open a module and press **Test** on the ribbon: it shows the reader's firmware, and saves every attempt in `connection-test.txt` next to `STACKS.exe`.

**Reader settings** also has the **Bus address** (FF reaches a single reader at any address), the **Poll interval**, the **Block byte order**, **Start reading when a tool opens**, and **Log reader communication**, which saves every frame sent to and received from the reader in `reader-communication.log`.

Supported readers are FEIG HF readers that speak the ISO host protocol. STACKS tries bus addresses FF and 00 and both FEIG frame styles, and uses the one the reader answers.

### PRH200 wands

FEIG's ID ISC.PRH200 wand connects over Wi-Fi or LAN and needs no driver or DLL.

1. Put the wand in ISO Host Mode with FEIG's ISOStart. In Scan, Buffered Read or Notification mode it collects tags on its own and refuses STACKS's commands; the Reader panel says so.
2. Find its IP address, for example with FEIG's Reader Discovery Tool, and make sure no other software is connected to it: a wand takes one connection at a time.
3. In **Reader settings**, choose **FEIG network reader**, enter the address and port (usually 10001), save, and press **Test**.

For Retagger, hold the wand on the tag until the chime; writing takes a moment longer than reading. If the wand slips off part way, put it back on the same tag and Retagger finishes the conversion. For Inventory and Shelf Order, sweep it along the shelf: each tag is read once, and repeats are ignored.

### Setting up Koha

Inventory, Shelf Order and Spine Labels need Koha; Tag Writer and Staff Circ can use it. You sign in once with your own Koha staff account, as in the staff interface, and every module uses that session. No API key is needed.

1. In **Koha settings**, enter the staff interface's address (for example `https://koha-staff.example.org`) and press **Save and sign in**. The address must be https://. You can also enter or change it in the sign-in window.
2. Enter your Koha username and password, and the two-factor code if your account uses one. Later, sign in from the top right of a module or from the start screen; STACKS also asks when something first needs Koha.
3. Each account needs the `catalogue` permission. For [Last seen updates](#last-seen-in-koha), it also needs `edit_items`.
4. For Staff Circ, also install ByWater Solutions' [Koha RFID plugin](https://github.com/bywatersolutions/koha-plugin-rfid) in Koha under **Administration → Plugins** (tested with version 0.10.1, for Koha 25.11 and later), and enable it.

STACKS signs in through the staff interface's own login page and uses the session cookie Koha gives it (`CGISESSID`) for Koha's REST API. You stay signed in until you sign out, close STACKS, or Koha ends the session (its `timeout` system preference); then sign in again to carry on. If a firewall such as Cloudflare stops that, or your library uses single sign-on, STACKS shows Koha's own login page in a browser view instead: sign in there, and STACKS takes over the session. It remembers to do that for that address, and keeps nothing the browser view stored.

STACKS 1.2 and earlier used a Koha API key. This version removes the saved key from the computer the first time it opens; delete the key in Koha too (**More → Manage API keys** on its user's page) if nothing else uses it.

Apart from the optional Last seen updates, STACKS only reads from Koha. It sends one request at a time, at least a second apart, pages through items by item number rather than by page offsets, and waits and retries when Koha or a firewall in front of it (such as Cloudflare) asks it to slow down. Code and status names come from a few short lists fetched before the pull rather than from Koha's `+strings` embed, which halves the time each page takes. A pull runs at roughly 500 items every 5 to 6 seconds, so a 25,000-item collection takes about 5 minutes.

## Staff Circ

Staff Circ lets Koha's staff interface use the reader as its RFID pad, through ByWater Solutions' Koha RFID plugin. The work happens in Koha: on Check out and Check in, the plugin reads the barcodes of the items on the reader, enters them for you, and asks STACKS to turn each item's security off as it's checked out and on as it's checked in. **On the reader** lists each item on the reader with its format and security and, while you're signed in to Koha in STACKS, whether Koha really checked it out or in.

![Staff Circ with three items just checked out in Koha](docs/screenshots/staff-circ.png)

### Settings

- **Rewrite older tags** (on the page, off by default): rewrites ITG 16, Tech Logic, 3M, Danish and plain-text tags as ISO 28560-2 as soon as they're read, before Koha sees their barcodes, and logs them in `retag-log.csv`. Their security stays as it was until Koha changes it.
- **Koha settings**: the staff address there may use the reader without asking, and signing in lets Staff Circ check Koha's answer.
- **ISO output**: the AFI for items in the library, set at check in, and for items on loan, set at check out; the owner institution goes on rewritten tags.
- **Tag formats**: which older formats Rewrite older tags reads, and the barcode rules.
- **Forget** (on the Koha card): asks again before other sites you allowed use the reader.
- **Reader settings** and **Sounds**.

### Setting up

1. Set up the reader: [USB readers and feusb.dll](#usb-readers-and-feusbdll).
2. Enter Koha's address, sign in, and install the RFID plugin: [Setting up Koha](#setting-up-koha).
3. Close any other RFID staff program. STACKS answers as MK Solutions' StaffStation does, on `127.0.0.1` port 4039, so Koha needs no other setting; only one program can use the port.
4. Open Staff Circ, then open Check out or Check in in Koha, or reload it. The first time, STACKS asks whether the Koha site may use the reader: **Allow** it, and reload the page. Browsers may also ask whether the site may reach devices on the local network; allow that too.

### How it works

- STACKS answers only programs on the same computer, and only pages from sites you allowed.
- Checking in sets the AFI for items in the library and checking out the AFI for items on loan. Tags that still use 3M's values (D7 and DA) keep them, and tags still in ITG 16's or Tech Logic's format get their own, 01 for security on and 00 for off. An item with several tags, such as a case and its disc, changes on all of them.
- A couple of seconds after each change, STACKS asks Koha's REST API whether the item really was checked out or in. The plugin turns security off before Koha checks an item out, and checks items out even when their security didn't change, so **Not checked out** (with a sound) points at an item with no security that isn't on loan.
- **Manual security toggle** opens a window for turning security on or off by hand, without checking anything in or out. Koha can't see the reader while the window is open, and items placed on it meanwhile stay hidden from Koha until they're lifted off.
- Nothing about what was checked in or out is kept: the list shows only what's on the reader now.

## Tag Writer

Scan an item's barcode (a USB barcode scanner works) or type it, then place the item's tag on the reader. Tag Writer writes the barcode in ISO 28560-2 format with DSFID 06, reads the tag back to check it, and plays a chime. Each barcode goes on one tag: the next tag waits for the next barcode, and the tag just written is left alone until it's lifted. A blank tag is written straight away; a tag that already holds data is left as it is and shown, with **Overwrite** to replace it. Tag Writer only writes while a single tag is on the reader, so a barcode can't land on the wrong item in a stack.

Every tag written is listed with what it held before and saved in `tag-writer-log.csv`; **Save results** exports the list.

![Tag Writer about to overwrite a tag that holds an older barcode](docs/screenshots/tag-writer.png)

### Settings

- **Look up in Koha** on the ribbon (**Look up items in Koha** on the page), off by default: shows each barcode's title and call number before its tag is written, and warns when Koha doesn't know the barcode or has it as withdrawn, lost or checked out. Many libraries tag items before they're catalogued, so the tag is written either way.
- **Tag formats**: the barcode rules (length, prefix and check digit) a barcode must pass.
- **ISO output**: the owner institution written with each barcode, and its security (AFI).
- **Koha settings**: the connection the lookup uses.
- **Reader settings** and **Sounds**: the short tone plays for a tag that already holds the barcode.

### Setting up

1. Set up the reader: [USB readers and feusb.dll](#usb-readers-and-feusbdll).
2. For the Koha lookup, sign in to Koha: [Setting up Koha](#setting-up-koha).

## Retagger

Place an item on the reader and Retagger reads the tag, decodes the item ID from its old layout, writes the same ID back in ISO 28560-2 format, reads the tag again to check it, and plays a chime. Tags that are already ISO, blank, locked or unreadable are listed with what went wrong and a different sound. Each tag is listed once: passing the wand over it again does nothing until you clear the list, though a tag that failed is tried again. Every result is saved in `retag-log.csv`.

![Retagger session with converted, skipped and failed tags](docs/screenshots/session.png)

### Settings

- **Write tags** on the ribbon (**Write ISO data to tags** on the page): when it's off, Retagger only reads, and lists the ID it would write.
- **Tag formats**: each older format on or off, ITG 16's header bytes, the Tech Logic layout, and the barcode rules (length, optional prefix and the mod-10 library check digit) an ID must pass to be written.
- **ISO output**: the owner institution (ISIL), the security after conversion (in the library, on loan, or as the tag was) and the AFI values for each.
- **Reader settings** and **Sounds**.

![Tag format settings](docs/screenshots/tag-formats.png)

### Setting up

1. Set up the reader: [USB readers and feusb.dll](#usb-readers-and-feusbdll) or [PRH200 wands](#prh200-wands).
2. Check that the barcode rules in **Tag formats** fit your barcodes, and that the AFI values in **ISO output** are what your security gates and returns machine expect.
3. Try a few known items with **Write tags** off: each tag is listed with the ID Retagger would write, and nothing changes. Then turn it on.

### How it works

| Format | Where the item ID is | Notes |
| --- | --- | --- |
| Danish data model / ISO 28560-3 | Text in bytes 3–18 | Used in the Nordic countries, Germany and elsewhere. Byte 0 holds the version and type of usage, then parts in the item and this part's number; a CRC in bytes 19–20 and the owner library (country and code) after it. Both nibble orders of byte 0 and blocks stored back to front are accepted; the CRC decides. Patron cards are left alone. Based on the Danish Standards [RFID data model for libraries](https://bibliotekutvikling.no/content/uploads/2024/11/dansk_rfid_datamodel.pdf) |
| 3M alphanumeric | Text in bytes 4–19 | Byte 0 is 04, byte 1 the item's place in its set, byte 3 the item type; a branch and library number follow. AFI D7 is secured and DA checked out. As documented by [Biblio::RFID::RFID501](https://metacpan.org/pod/Biblio::RFID::RFID501) |
| ITG 16 | ASCII in bytes 4–19 | Byte 0 is a header; 00, 10 and 16 are accepted by default. AFI 01 is security on and 00 security off |
| Tech Logic Item | A binary number in bytes 12–19; bytes 0–11 are empty | "6.5 byte" or word-swapped "7 byte" layout, optionally with the last character in the low 6 bits. AFI 01 is security on and 00 security off |
| Plain text | Letters and digits from byte 0, ended by a zero byte | Some systems write the barcode as text. Only IDs that match the barcode rules count |
| ISO 28560-2 (written) | Primary item identifier, ISO/IEC 15962 compaction | DSFID 06, optional owner institution (ISIL), configurable AFI, nothing locked |

Each format can be turned off in **Tag formats**, for instance to leave ISO 28560-3 tags as they are. Formats from vendors that haven't published them (Checkpoint and others) aren't supported; a few tags saved with **Inspector** are enough to add one. When a Tech Logic tag could be read more than one way, Automatic layout picks the reading that matches the barcode rules and refuses to guess when several do.

With **Keep the tag's current state** in **ISO output**, the old AFI is read as its format means it: the on-loan AFI in **ISO output**, C2, 3M's DA, the legacy 9D and 91, and 00 on ITG 16 and Tech Logic tags become the AFI on loan, and anything else the AFI in the library. A conversion that stops part way keeps that decision when it finishes.

Writes are ordered so a tag lifted part way through never passes as finished: data blocks from the highest down to block 0, then the AFI, then DSFID 06. Put the item back and Retagger finishes the conversion.

Some library systems lock the blocks that hold their item ID. If those blocks lie past the end of the new ISO data, Retagger leaves them as they are: the ISO data ends with a zero byte, and readers stop there. A lock where the new data has to go means the tag needs replacing. Older NXP ICODE SLI chips also refuse writes sent with the ISO option flag set, so the reader's ISO 15693 write option (CFG4 in FEIG's ISOStart+) must be automatic or 0. Retagger checks that setting when such a tag refuses a write, and Inspector shows it.

## Spine Labels

Spine Labels prints spine labels for catalogers, one label per page, on any Windows printer. It needs no reader. Scan barcodes into a batch (a scanner that sends Enter after each barcode works): each is looked up in Koha and offered its branch's matching templates, and you can pick another. **Review labels** shows each label at its real proportions, for last edits, and **Print** sends the batch to the printer in scan order.

Each branch has as many templates as it needs. A template lays out the label line by line from fixed text, Koha fields (call number, title, author and author cutter, collection, item type, location, series, volume, year, Accelerated Reader data and others) and custom keys such as `MARC.521.a`, each with its font, size, weight, capitalisation, prefix and trimming. Matching rules on item type, location, collection or any field decide which items a template is offered for: **Match any (OR)** or **Match all (AND)**. The preview colours each line as in the builder and flags text that won't fit.

![Spine label templates for a branch, with a sample label](docs/screenshots/spine-labels.png)

### Settings

- **Print settings**: the units, the label size new templates start from (1.25 × 1 inch by default), the preferred printer, whether the Windows print dialog opens, and whether the printer's margins or STACKS's own are used.
- **Item lookup**: Koha's REST API with the Koha settings, or SIP2 for older systems (server, port, institution code, username, password, TLS and checksums). TLS is on by default; without it, the SIP password crosses the network unencrypted. **Forget password** removes the saved one.
- **Title words**: the words **First word of title** skips, such as *a*, *an* and *the*.
- **Auto-Query** (on the Scan page): looks each barcode up as it's added.
- **Branches** and **Templates** (on the page): each branch's code, and its templates' size, lines and matching rules.

### Setting up

1. Sign in to Koha with an account that has the `catalogue` permission: [Setting up Koha](#setting-up-koha). Or choose SIP2 in **Item lookup**.
2. In **Print settings**, choose the printer and the label size.
3. On **Branches**, add each branch by the exact library code Koha gives as an item's home library. Spine Labels offers only that branch's templates for its items.
4. On **Templates**, choose a branch and **New template**: set the size, add the lines, and add the rules for the items it's for. Or **Import templates** from another computer or Chiroprinter.

![Building a template, with each line in its own colour](docs/screenshots/template-builder.png)

### How it works

**Export templates** saves chosen branches, their templates and the skipped title words as a JSON file for other computers; credentials, Koha settings and printer settings stay behind. **Import templates** takes those files, and Chiroprinter's, and shows what's new or changed before anything is overwritten. Branches and templates are kept in `spine-labels.json` in the data folder; the SIP password, if any, in Windows Credential Manager.

## Inspector

Place a tag on the reader and Inspector reads all of it, writing nothing:

- **Tag**: the UID, the chip's maker and type (NXP ICODE and TI Tag-it families are named), the DSFID and AFI bytes with what they mean, the memory size, which blocks are locked or can't be read, and the reader's ISO 15693 write option.
- **Format**: the layout Retagger and Inventory see, field by field, with the bytes each field comes from: every ISO 28560-2 data element and its compaction, the Danish data model's version, type of usage, parts, CRC and owner library, 3M's item type, set, branch and library, and so on. For a layout STACKS doesn't know, it lists any readable text in the data.
- **Memory**: every block in hex and as text, with lock state.

Each tag is read when it's placed on the reader; **Read again** (F5) reads the tags on it once more. **Copy** puts one tag's details on the clipboard as text, and **Save all** (Ctrl+E) writes every tag read this session to a text file, which is the easiest way to share a tag from an unsupported system.

![Inspector showing a Danish data model tag](docs/screenshots/inspector.png)

### Settings

- **Tag formats**: the formats and barcode rules it decodes with, the same as Retagger's.
- **Reader settings**.

### Setting up

1. Set up the reader: [USB readers and feusb.dll](#usb-readers-and-feusbdll) or [PRH200 wands](#prh200-wands).

## Inventory

**New inventory** asks what you're checking: a library, then one or more shelving locations from drop-downs filled from Koha's LOC list for that library, and optionally a collection, an item type and a call number range. STACKS pulls those items from Koha's REST API in one go, with their status, and keeps the report on disk. From then on every scan is checked against that report without asking Koha again, so scanning is instant and works offline. Scans are saved as they happen, so STACKS can be closed and the inventory picked up later.

![Inventory with a problem item just scanned](docs/screenshots/inventory.png)

### Settings

- **Inventory rules**: which Koha statuses count as problems (withdrawn, lost, checked out, damaged, not for loan, restricted, at another library, outside the call number range, away from its permanent location), the security check, a tick for each item found, and [Last seen updates](#last-seen-in-koha).
- **Koha settings**: the connection the report is pulled with.
- **ISO output**: the on-loan AFI the security check looks for, with the common C2, DA, 9D and 91, and 00 on ITG 16 and Tech Logic tags.
- **Tag formats**: the formats and barcode rules tags are read with.
- **Reader settings** and **Sounds**.

### Setting up

1. Sign in to Koha: [Setting up Koha](#setting-up-koha). Last seen updates also need the `edit_items` permission.
2. Set up the wand or reader: [PRH200 wands](#prh200-wands) or [USB readers and feusb.dll](#usb-readers-and-feusbdll).
3. Check **Inventory rules**, then use **New inventory** and **Pull report**.

![The New inventory form](docs/screenshots/new-inventory.png)

### How it works

| List | What's in it |
| --- | --- |
| Missing | Items Koha says should be on these shelves that haven't been scanned, in shelf order |
| Problems | Scanned items whose Koha status needs attention, items whose tag says on loan though Koha says they aren't checked out, and tags with no readable item ID |
| Not in report | Scanned items that aren't in this report, such as items from another location or library |
| Found | Scanned items that are in the report and in order |

Items that are checked out, lost, withdrawn, on order or at another library aren't expected on the shelf, so they are never listed as missing. Ending an inventory keeps its files as the previous one.

The security check reads each tag's AFI as it's scanned. An item whose tag says on loan while Koha says it isn't checked out is a problem: the security gates wouldn't stop it.

**Save reports**, which **End inventory** also offers, writes three CSV files into a folder, named after the date, library and location:

| Report | One row per |
| --- | --- |
| missing | item expected on the shelves and not scanned, with its Last seen date |
| problems | problem item or unreadable tag, with what's wrong |
| scanned | scan, oldest first: on the list, problem, not in the report or no item ID, with the tag's AFI and the Last seen update |

### Last seen in Koha

**Update each scanned item's Last seen date in Koha**, in **Inventory rules**, is off by default. When it's on, each item in the report that you scan gets its Koha Last seen date set to when it was scanned, through `PUT /api/v1/biblios/{biblio_id}/items/{item_id}` with only `last_seen_date` in the body (Koha 23.05 and later). That is the only change STACKS makes in Koha. Updates go one at a time, a second apart, while you carry on scanning, and are remembered with the inventory, so closing STACKS doesn't send any twice. The account signed in needs the `edit_items` permission as well as `catalogue`.

Koha's item update sets `extended_subfields` (the item's extra 952 subfields) to empty whenever it changes an item, so STACKS skips items that have any, and the scanned report lists them as skipped. If updates stop, because the key lacks the permission or the network is down, the inventory says why and **Try again** carries on.

## Shelf Order

**New report** pulls the items and call numbers of the shelves you're checking, with the same choices as a new inventory. Shelf Order keeps its own report, apart from any inventory in progress. Then sweep the wand along the shelves: items in order tick, and an item out of place buzzes and says where it belongs, such as *between FIC BAKER and FIC CASTILLO*. Items not in the report are listed too, since they may belong on other shelves. **Save reports** writes the items out of place, those not in the report, and the whole sweep in scan order. Shelf Order writes nothing to tags or to Koha.

![Shelf Order with three items out of place](docs/screenshots/shelf-order.png)

### Settings

- **Sweeping left to right** or **right to left** (on the page): right to left when call numbers go down the way you sweep.
- **Koha settings**: the connection the report is pulled with.
- **Tag formats**: the formats and barcode rules tags are read with.
- **Reader settings** and **Sounds**.

### Setting up

1. Sign in to Koha: [Setting up Koha](#setting-up-koha).
2. Set up the wand: [PRH200 wands](#prh200-wands).
3. Use **New report** and **Pull report** for the shelves you're checking.

### How it works

Out of place means out of the longest run of scans that's already in call number order (Koha's call number sort key), so one book in the wrong spot is flagged rather than everything after it. Tags the wand reads in the same moment are taken in either order, and items with the same call number are in order whichever way round they stand. A book far ahead of its neighbours is flagged once the next item along shows it. Start a **New sweep** for each run of shelves you scan in one go.

## Self Check

**Start Kiosk Mode** fills the screen with Self Check, for patrons. They sign in by scanning their library card (or typing it on the screen) and entering their PIN, then check items out by placing them on the reader, which turns each one's security off, or by scanning their barcodes. Items Koha refuses say why, and are retried if they're lifted and put back; so is an item whose security didn't go off. **My account** shows their loans, which they can renew, their holds ready to pick up and what they owe. **I'm done** offers a printed or emailed receipt, or none; a session nobody touches asks if they're still there, then signs them out without one.

While nobody is signed in, the welcome screen lists the library's upcoming events from its RSS feed, with their pictures, by day; a tap opens an event in full. After a few idle minutes a screensaver shows the events as a full-screen slideshow, with a different transition each time, or the pictures in a folder of your choosing, on the theme's background colour like the rest of the kiosk. Your library's name and logo head the screen; the logo is shown at a set height, so square and wide logos both fit. The same logo heads printed receipts unless you turn that off.

![The kiosk's welcome screen, with the library's upcoming events](docs/screenshots/self-check.png)

Kiosk Mode leaves nothing else within reach. The kiosk covers the whole screen and stays on top, and no window, menu, key or shortcut of STACKS works. On Windows, STACKS also blocks the Windows key, Alt+Tab, Alt+Esc, Ctrl+Esc, Ctrl+Shift+Esc, Alt+F4 and swipes in from a touchscreen's edges, and keeps the screen on and the computer from sleeping whatever the power plan says. No program can block Windows+L, Ctrl+Alt+Delete or three- and four-finger swipes, so the **Kiosk** page turns the Windows key's shortcuts (Windows+L too), Ctrl+Alt+Delete's Lock, Switch user, Sign out, Change password and Task Manager, and touchscreen swipes from the edges and with three or four fingers off, until you restore them there. Staff leave with the exit keys (Ctrl+Alt+F2 unless you change them), which only ask for the staff PIN.

![A patron's session: one item checked out, one refused](docs/screenshots/self-check-session.png)

### Settings

**Self Check Settings** has six pages:

- **Kiosk**: your library's name and logo, the heading and welcome, the kiosk's name for its reports, whether patrons enter a PIN, how many seconds an idle session lasts, the exit keys (one key with at least two of Ctrl, Alt and Shift) and the staff PIN, kept only as a salted hash. On Windows, **Turn them off** and **Restore them** for the Windows key's shortcuts (Windows+L too), Ctrl+Alt+Delete's Lock, Switch user, Sign out, Change password and Task Manager, and touchscreen swipes from the edges and with three or four fingers. These are Windows' own settings, most of which only an administrator can change, so Windows asks for administrator permission (on a standard account, an administrator's name and password). They stay off, kiosk or not, until you restore them, so nobody can lock the computer, open Task Manager or use the Windows key's shortcuts as that Windows user meanwhile. Switch user and edge swipes go for every Windows user of the computer, as Windows only offers those for the whole computer; the rest go for the Windows user STACKS runs as. Some only take effect once you sign out of Windows and back in, or restart. The power button stays, and doesn't open the Windows session to anyone.
- **SIP2**: Koha's SIP2 server, port, institution, username, password, location, TLS (on by default) and checksums. **Save and test** logs in and asks the server for its status.
- **Email**: the mail server receipts and reports go through: address, STARTTLS, TLS or none, port, login and the From address. **Save and send test** sends a test message.
- **Receipts**: printed receipts and the printer, emailed receipts and their subject, and text for the top and bottom of each receipt. **Print the logo at the top** (on by default) heads each printed receipt with the logo chosen on **Kiosk**, centred and in shades of grey, up to 18 mm tall and 60% of the printed width; a clear background prints as plain paper. Turn it off for a text-only receipt; with no logo chosen, receipts have none. A printed receipt is as wide as the printer's paper and only as long as its text; if a receipt printer still feeds a whole page, choose its roll paper size (such as 80 × 3276 mm) in the printer's preferences.
- **Events and screensaver**: the events feed's address (LibraryCalendar feeds and ordinary RSS both work), which branches to show and how many days ahead, how often to refresh, and the screensaver: after how many minutes, the events or a folder of pictures, and how long each slide shows.
- **Reports**: report emails: to whom, daily, weekly or monthly, and at what hour.

### Setting up

1. In Koha, make a patron for the kiosk with the `circulate` permission, and add it to Koha's SIP2 configuration as an account with its branch as institution.
2. In **Self Check Settings**, set the SIP2 server on **SIP2** and **Save and test**, then set the staff PIN on **Kiosk**. Kiosk Mode won't start without both. On Windows, also **Turn them off** under **Windows key, Ctrl+Alt+Delete and touch gestures** there.
3. Optionally, set up **Email** for emailed receipts and reports, and the events feed.
4. Connect the reader ([USB readers and feusb.dll](#usb-readers-and-feusbdll)) and a barcode scanner that sends Enter after each barcode, then **Start Kiosk Mode**.

### Kiosk Stats

Every kiosk logs what it does, item by item but never by patron: sign-ins, checkouts, renewals, refusals, security left on, receipts and timeouts, with a random code per visit so a visit's lines go together. No card number, name, PIN or email address goes into the log. **Kiosk Stats** totals it over today, yesterday, this or last week, month or year, or any days you choose, by hour, day, week or month: figures for each, a chart of checkouts, a table of everything, and why checkouts were refused. **Export** saves the report as CSV for Excel, and **Email report** sends it to the report recipients. With **Reports** set up, STACKS also emails yesterday's, last week's or last month's report on its own, at the hour you choose, while it's open; one missed while it was closed goes when it opens again. Each kiosk reports on its own log.

![Kiosk Stats for a month, by day](docs/screenshots/kiosk-stats.png)

## Security

### Passwords and secrets

STACKS never saves a Koha password or session: the password is only sent to your Koha to sign in, and the session cookie is only in memory. It keeps the SIP2 passwords and Self Check's mail server password only in the system's credential store, never in its own files: Windows Credential Manager, encrypted for the Windows user, or on Linux the desktop keyring (through `secret-tool`). If the store can't take a secret, nothing is saved.

- Each secret is saved under the server and user it's for, and only sent there: change the SIP server or username, and STACKS asks for it again.
- **Forget secret** in **Koha settings** and **Forget password** in **Item lookup** remove them from the store.
- STACKS 1.0.0 kept the Koha secret in `settings.json`, encrypted for the Windows user. STACKS now moves it to Credential Manager the first time it opens, and takes it out of the file.
- Only the modules that use Koha get the secret. It isn't written to logs, reports or exports, and **Export templates** leaves all credentials behind.
- Self Check's staff PIN is kept only as a salted PBKDF2 hash, and patrons' PINs are only sent to Koha, never kept.

### On the network

- Koha is only reached over https, with its certificate checked. An http:// address is refused, so the secret never crosses the network unencrypted; only a Koha on the same computer may use http.
- SIP2 uses TLS by default, with the server's certificate checked. Without it, the SIP username and password cross the network unencrypted, and **Item lookup** and Self Check's **SIP2** page say so.
- Self Check's mail goes over STARTTLS or TLS with the server's certificate checked, unless you choose none for a server on your own network. Its events feed is fetched from the address you give, and pictures from the addresses the feed names.
- Staff Circ's service listens only on `127.0.0.1` port 4039, so only programs on the same computer reach it, and it answers only pages from Koha sites you allowed.
- The update check asks GitHub for the latest release when STACKS opens, and sends nothing else.

### In Koha

- STACKS only reads from Koha, except the optional [Last seen updates](#last-seen-in-koha). It works with the permissions of whoever is signed in, and Koha records Last seen updates as theirs.
- Staff Circ keeps nothing about what was checked in or out. The logs and reports in the data folder hold barcodes, call numbers and tag data, never patron details.
- Self Check's log holds items, never patrons. Receipts show only the last four characters of the card, and the kiosk shows patrons' email addresses only in part. Give its SIP2 account only what self-checkout needs.

## About and updates

**About** shows the version and the full GPLv3 license, with a **Check for updates** button. On launch, STACKS also checks the latest public GitHub release and offers a link when it is newer; it sends nothing but the request itself. The project page link opens the project on GitHub.

## Themes

**Appearance** chooses the colours. **Match Windows** (the default) follows Windows' light or dark mode, and there are a dozen other themes. **Create custom theme** lets you pick every colour yourself, starting from any theme, and shows it on the window as you go. STACKS darkens or lightens text and accents a little where they'd be hard to read.

A custom theme is saved as `theme.xml` in the data folder. To use it on other computers, **Export** it and **Import** it there, or copy `theme.xml` into their data folders. It's a short, readable file: a name, light or dark, and a colour for each part of the window.

![Making a custom theme, shown on the window as it's made](docs/screenshots/theme-editor.png)

## Build

Linux, with Qt 6.5 or later (`qt6-base qt6-declarative qt6-svg qt6-webengine`):

```bash
bin/test     # build and run the tests
bin/demo     # open STACKS with the simulated reader and a made-up Koha report
```

The simulated reader answers the same FEIG protocol frames as a real one, so the preview and the tests exercise the real reader code. In Retagger and Inspector, **Ctrl+1** to **Ctrl+9** place fictional tags on it; in Inventory, **Ctrl+1** to **Ctrl+5** scan an item on the list, a problem item, an item not in the report, a blank tag and an item whose tag says on loan; in Shelf Order, **Ctrl+1** to **Ctrl+4** scan the next item along, one out of place, one not in the report and a blank tag; in Staff Circ, **Ctrl+1** to **Ctrl+3** place an ISO, ITG 16 or 3M tag, and **Ctrl+4** and **Ctrl+5** check everything on the reader out or in as Koha would. **Ctrl+0** takes them away. The demo keeps its inventory and shelf report in `inventory-demo` and `shelf-order-demo`, apart from real ones, and pretends to update Last seen. The tests run the Koha client against a small fake Koha server on a local port, and Self Check against a fake SIP2 server and mail server; `STACKS_TEST_SHOTS=folder build/selfcheck_tests kioskScreenshots` saves pictures of the kiosk, Kiosk Stats and Self Check's settings.

Windows, with Qt 6.8 for MSVC 2022 and its Qt WebEngine, Web Channel and Positioning modules, the Visual Studio C++ Build Tools and CMake, from a developer prompt with Qt's `bin` on `PATH`:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
./bin/package-windows.ps1
```

The packaging script bundles the Qt and MSVC runtimes and Qt's Schannel TLS plugin for HTTPS, checks the executable is x64, smoke-tests the portable folder and writes `dist/STACKS-<version>-Windows-x64.zip`. Add `-FeusbDll path\to\feusb.dll` to include FEIG's DLL in a package for your own use. The GitHub Actions workflow builds and tests on Linux and Windows and uploads the ZIP.

## License

STACKS is licensed under the GNU General Public License version 3. See [LICENSE](LICENSE).
