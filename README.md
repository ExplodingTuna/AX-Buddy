# AX Buddy 0.2.2

Native, offline cruise companion for the XBT host laptop. Target: MX Linux 23.x Libretto / Debian 12 Bookworm, amd64. C++17, Qt 5.15 Widgets, Qt Serial Port, Qt Network, SQLite, libarchive and CMake. No Python or Wine dependency for AX Buddy itself. AMVERSEAS continues to use its existing Wine installation.

## Build status
This is a lab test build. Keep the previous installer and export settings and cruise records before upgrading. The package upgrades the existing application in place. To roll back, reinstall the earlier .deb with sudo apt install --allow-downgrades ./ax-buddy_0.2.0_amd64.deb and restore backups if needed.

## Build and install on MX 23.x

Use an MX 23.x or Debian 12 amd64 build machine with repository access for the build dependencies. Unzip this source archive, open a terminal inside the AX-Buddy directory, and install the build dependencies once:

```bash
sudo apt update
sudo apt install build-essential cmake qtbase5-dev libqt5serialport5-dev libarchive-dev libqt5sql5-sqlite dpkg-dev
```

Then build the application, run the estimator tests and create the Debian package:

```bash
bash build-deb.sh
```

The resulting package is `build/ax-buddy_0.2.2_amd64.deb`. Install it with:

```bash
sudo apt install ./build/ax-buddy_0.2.2_amd64.deb
```

Launch **AX Buddy** from the MX applications menu, or run `ax-buddy` in a terminal. Installation creates a desktop menu entry and an icon. The package contains no autostart entry or service. To install on an offline spare laptop, bring the package plus any missing Debian 12 runtime dependency packages for that laptop. If all required libraries are already installed, the AX Buddy package installs offline. Build once against Debian 12 before transferring the resulting package to spare MX 23.x machines.

To remove the installed program, use `sudo apt remove ax-buddy`. Application data is stored in the normal Qt per-user application data location (printed by Qt's `QStandardPaths::AppLocalDataLocation`), including `settings.json` and `cruises.sqlite`. Back up active cruise records through Settings before moving to another laptop. The database is independent of AMVERSEAS.

A standalone calculation test also works without Qt or CMake:

```bash
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Isrc src/estimator.cpp tests/estimator_test.cpp -o /tmp/ax-buddy-estimator-test
/tmp/ax-buddy-estimator-test
```

## First setup

Notes and deployments are available immediately. In Cruise Files, save optional post-cruise details before scanning. Archive copy exports a separate JSON backup. Clear working records preserves the old set in the records list. The default Wine prefix is `~/.wine`. The AMVERSEAS process-match field is a configurable executable-name heuristic and should be verified against the running host processes.

Default configuration:

| Equipment | Wine COM | Expected USB | Baud |
|---|---|---|---|
| Transmission | COM7 | ttyUSB1 | 4800, provisional |
| GPS | COM8 | ttyUSB2 | 4800 |
| Autolauncher | COM9 | ttyUSB3 | Unconfirmed |
| Spare | COM10 | ttyUSB4 | Unconfirmed |
| Weather Station | COM11 | ttyUSB0 | Unconfirmed |

Actual Wine mapping and device existence are checked at runtime. An existing device node does not establish that equipment is communicating.

The current AX-RDP repository defaults are 192.168.1.80 (host), 192.168.1.1 (Pi Ethernet), and 10.42.0.198 (client). The role is read from /etc/rdp-dual-role/role; the network check reads the local address/interface, pings the configured Pi and client, and checks the XRDP TCP port and established sessions. Configure the shared-folder path to display its local availability. These checks do not change network settings.

AutoFTP defaults:
- Java: /usr/bin/java
- JAR: ~/.wine/drive_c/users/Public/Documents/AMVERSEAS_V10/AutoFTP/AutoFTP.jar
- Log: ~/auto_ftp_logs/log.txt
- Queue: ~/auto_ftp_queue
- Persistent Unknown Error threshold: 30 minutes (adjustable)

AutoFTP command view reconstructs indicated actions from the read-only log, marking the inferred command lines explicitly. Raw Log displays the original messages. The actual JAR uses the format `d MMM yyyy HH:mm:ss z` for its GMT timestamps. The Start button launches the configured JAR as a detached process and avoids a duplicate Java process. Stop sends SIGTERM to the single revalidated process after a rider confirmation. AX Buddy never issues rasdial operations. Check termination and log parsing on the host before using these controls with a live transmission.

## Deployment estimator

Configure one **AX10 drop plan** in Settings → Drop Plan. The actual boundaries and spacings have not been supplied, so the initial plan is empty. Use the direction of the stored list (eastbound or westbound). Each segment specifies Distance (km), Longitude (arcminutes), or Latitude (arcminutes), its spacing, and the geographical exit boundary before the next segment. Enter signed decimal degrees for the boundary (west and south negative). For a latitude boundary, enter N or S for the crossing direction in the saved forward plan. The final row extends to the end of the route. For example, an illustrative longitude boundary at 79° W would be entered as -79; its actual AX10 spacing must come from the cruise plan.

The rider enters remaining probes and minutes until the next launch manually. Recent deployments accept signed decimal degrees or degrees and decimal minutes with cardinal direction, e.g. `25 45.123 N` and `79 12.456 W`. Each record has a full UTC date and time. Rows can be edited, dragged, reversed, individually removed or cleared. Mark individual records Exclude as needed.

The estimator uses up to the configured sample count (8 by default), looking farther back to skip intervals smaller than the configured percentage of the applicable spacing (20% by default). It derives speed from total great-circle distance divided by elapsed time, and course and geographical rates from net latitude and longitude movement. East/west direction is inferred from recent records, and a manual override is available. The newest actual deployment is the forecast anchor even if excluded from movement averaging. Changing spacing at a boundary assumes the accumulated distance from the previous launch is retained. Forecasts use constant motion and UTC clock time, limit projection to seven days, and include a live refill countdown. Confirm the manual countdown after new deployment data, then recalculate. Set the preferred refill reserve under Settings → Refill Estimator. Zero defaults to empty. A reserve of two makes refill due after the sixth of eight remaining launches.

The warning lead time defaults to 30 minutes. Warnings include both changes in spacing and changes between distance/coordinate-based methods. The rider must apply the planned setting changes in AMVERSEAS.

## Cruise files

Each of the six groups has an individually configurable file/directory path, match pattern, compression checkbox and optional flag in Settings → Cruise File Paths. Default archive and profile paths come from the XBT manual and can require adjustment on the host. Weather data's directory is intentionally blank until confirmed. The app scans recursively when a directory is configured for file matching. A source configured as a data folder with ZIP enabled is compressed in its entirety, including any older files still within it. Confirm the actual AX10 folder contents and select the proper source folder before collecting.

- XbtCruiseData*.zip: newest timestamped archive.
- XbtDataRecorder.zip: ZIP folder, or copy an existing archive if a file is selected.
- HistoryProfiles.txt: copy.
- Cruise report: most recent match for the configured path and pattern, default *.rtf.
- AXWeatherStation.zip: ZIP folder or copy an existing archive.
- TransmissionQueue.zip: optional; ZIP folder or copy existing archive.

The review table exposes the selected path, date and any age warning against the optional UTC start date or latest recorded deployment. A date embedded in an AMVERSEAS filename is interpreted as UTC, subject to host verification. Files with ambiguous timing can be reviewed by choosing another match. For report files after the end date, the app permits the rider's selection.

Each collection creates a uniquely named destination directory, with Cruise Submission and AX Buddy Logs subfolders. Existing files are copied and checked using SHA-256 before and after copying. New ZIPs are created at the destination, checked against hashes of their entries, and verified for changes to the source tree before publishing. A detected source change is reported as an issue. No source files or folders are moved or removed. The copied logs include rider notes, system events, deployment history, and AutoFTP log when available.

## Lab checks before field use

1. Use test records and check that its notes, edits, UTC timestamps, estimator history, settings and backups survive restarting AX Buddy.
2. With AMVERSEAS closed, connect a known GPS on COM8 at 4800 baud. Verify the actual serial mapping, NMEA scanner, serial data display and disconnect on leaving Diagnostics. Confirm weather-station baud and COM11 operation.
3. Verify process detection and log timestamps using AutoFTP on the existing laptop. Confirm manual start/stop, duplicate prevention and that closing AX Buddy leaves AutoFTP running. Test repeated Unknown Error warnings on a saved sample of the log.
4. Enter the actual AX10 plan and validate predicted transitions and refill times in both directions against historical deployment positions and timestamps.
5. Verify the six source paths and compression preferences against a completed cruise, export to a separate directory and compare source files with the checked output.
6. Verify AX-RDP monitoring with the Pi and cabin client online and offline, and check that no role or network changes are applied.
7. Install the generated package on the spare MX 23.x laptop and restore a test settings file and separate cruise backup.


## Version 0.2.2 operating notes

- In Settings → Refill Estimator, choose HistoryProfiles.txt and optionally enter a UTC start date. Blank path disables import. The importer assumes the AX10 comma-separated format and UTC timestamps. It polls every 30 seconds, waits about five seconds for stable size and modification time, then reads a snapshot without writing to the source. The first pass considers the last 256 KiB and up to 100 recent valid entries. Appends resume at a saved byte offset with a short overlap check. A replacement, truncation or larger append triggers the bounded tail scan. This is a recent history aid, not a full archive. Same-time duplicates are skipped. Confirm count and next launch manually whenever history changes.
- Diagnostics opens locked. Close AMVERSEAS before enabling. Leaving the tab or quitting resets it.
- Dashboard → AX-RDP → Details includes network checks. Remmina and pactl checks reflect this local login. A remote sound sink can be invisible to this session. Switch role uses XFCE Terminal and sudo with the existing /usr/local/bin/rdp-role host or client command. Use locally since it can interrupt remote access. No role script is installed by AX Buddy.
- Export diagnostics saves a local text report. Review device paths, network details and warnings before sharing. No report is sent automatically.
- Backups are under Settings → Appearance & Backup. AutoFTP is never automatically restarted. Check the physical ports, timestamps, drop plan, compression choices, audio and network on a spare MX laptop before use.
