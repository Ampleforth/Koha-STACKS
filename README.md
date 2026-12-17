# Retagger

Retagger rewrites legacy library RFID tags as ISO 28560-2. Place an item on a FEIG HF USB reader and Retagger reads the tag, decodes the item ID from its ITG 16 or Tech Logic Item layout, writes the same ID back in ISO 28560-2 format, reads the tag again to check it, and plays a chime. Tags that are already ISO, blank, locked or unreadable are listed with what went wrong and a different sound.

It is a portable Windows x64 app built with Qt Quick, in the same style as [Chiroprinter](https://github.com/Ampleforth/Chiroprinter). A Linux build with a simulated reader shows the whole interface without hardware.

![Session view with converted, skipped and failed tags](docs/screenshots/session.png)

## What it reads and writes

| Format | Where the item ID is | Notes |
| --- | --- | --- |
| ITG 16 | ASCII in bytes 4–19 | Byte 0 is a header; 00, 10 and 16 are accepted by default |
| Tech Logic Item | A binary number in bytes 12–19; bytes 0–11 are empty | "6.5 byte" or word-swapped "7 byte" layout, optionally with the last character in the low 6 bits |
| ISO 28560-2 (written) | Primary item identifier, ISO/IEC 15962 compaction | DSFID 06, optional owner institution (ISIL), configurable AFI, nothing locked |

Barcode rules (length, optional prefix and the mod-10 library check digit) decide which decoded IDs are written. When a Tech Logic tag could be read more than one way, Automatic layout picks the reading that matches the rules and refuses to guess when several do.

Writes are ordered so a tag lifted part way through never passes as finished: data blocks from the highest down to block 0, then the AFI, then DSFID 06. Put the item back and Retagger finishes the conversion.

![Tag format settings](docs/screenshots/tag-formats.png)

## Windows

1. Install FEIG's USB driver for HF readers (`setup_feigidusb`, version 3.26 or later).
2. Extract the Retagger ZIP anywhere, a USB drive included.
3. Copy the 64-bit `feusb.dll` (version 6 or later) from FEIG's driver package next to `Retagger.exe`. It is FEIG's file and is not included.
4. Close other software that uses the reader, then open `Retagger.exe`. **Settings → Reader → Test connection** shows the reader's firmware.

Try a few known items with **Write ISO data to tags** turned off first: each tag is listed with the ID Retagger would write, and nothing changes. `Retagger demo (no reader).cmd` opens the simulated reader.

Settings and `retag-log.csv`, which records every tag, live in `%LOCALAPPDATA%\Retagger`. **Log reader communication** adds `reader-communication.log` with every frame sent to and received from the reader.

Supported readers are FEIG HF readers that speak the ISO host protocol: USB readers such as the ID MR103 and ID ISC.MR102 through FEIG's driver, and network readers such as the ID ISC.PRH200 wand over Wi-Fi or LAN. Retagger tries bus addresses FF and 00 and both FEIG frame styles, and uses the one the reader answers; **Test connection** saves every attempt in `connection-test.txt` next to `Retagger.exe`.

### PRH200 wands

1. Put the wand in ISO Host Mode with FEIG's ISOStart. In Scan, Buffered Read or Notification mode it collects tags on its own and refuses Retagger's commands; the Reader panel says so.
2. Find its IP address, for example with FEIG's Reader Discovery Tool, and make sure no other software is connected to it.
3. In **Settings → Reader**, choose **FEIG network reader**, enter the address and port (usually 10001), save, and use **Test connection**.

Hold the wand on the tag until the chime; writing takes a moment longer than reading. If the wand slips off part way, put it back on the same tag and Retagger finishes the conversion.

## Build

Linux, with Qt 6.5 or later (`qt6-base qt6-declarative qt6-svg`):

```bash
bin/test     # build and run the tests
bin/demo     # open Retagger with the simulated reader
```

The simulated reader answers the same FEIG protocol frames as a real one, so the preview and the tests exercise the real reader code. **Ctrl+1** to **Ctrl+6** place fictional tags on it and **Ctrl+0** takes them off.

Windows, with Qt 6.8 for MSVC 2022, the Visual Studio C++ Build Tools and CMake, from a developer prompt with Qt's `bin` on `PATH`:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
./bin/package-windows.ps1
```

The packaging script bundles the Qt and MSVC runtimes, checks the executable is x64, smoke-tests the portable folder and writes `dist/Retagger-<version>-Windows-x64.zip`. Add `-FeusbDll path\to\feusb.dll` to include FEIG's DLL in a package for your own use. The GitHub Actions workflow builds and tests on Linux and Windows and uploads the ZIP.

## License

Retagger is licensed under the GNU General Public License version 3. See [LICENSE](LICENSE) and [THIRD-PARTY-NOTICES](THIRD-PARTY-NOTICES).
