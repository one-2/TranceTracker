# The performance log and LOAD VIEW

TranceTracker records how hard it works, to find slow spots while it is being built.

| SETTINGS row | Default | Effect |
|---|---|---|
| PERF LOG | ON | Records, keeps and sends the log. OFF stops all three and deletes the records on the device. |
| LOAD VIEW | OFF | Shows the loads in two lines at the top of the screen. |

## Records

One JSON object a line, one record every 30 s. A record covers the 30 s before it. None is written
while the app is off the screen and silent.

| Field | Meaning |
|---|---|
| `v` | Format version, 1. |
| `time` | UTC, `YYYY-MM-DDTHH:MM:SSZ`. No time zone. |
| `build` | The git commit built, 10 characters, or `unknown`. |
| `platform` | `android`, `web`, `linux`, `windows`, `macos`, `handheld` (PortMaster, NextUI) or `miyoo`. |
| `device` | Android: the product model. Linux: the board or product model. Web: the kind of system only. Else `unknown`. |
| `cpus` | Logical CPU count. |
| `rate` | Audio sample rate, Hz. |
| `frames` | Frames the audio device takes at once (the most lately). |
| `blocks` | Audio callbacks measured. |
| `load_median`, `load_worst` | Callback time as a percentage of the time its sound lasts. 100 = too slow. The median has 0.1 steps and stops at 200. `null` with no callback. |
| `late` | Callbacks that took 100 % or more. |
| `xruns` | Underruns the audio device counted. Android with AAudio only; else `null`. |
| `voices` | The most sampler and SoundFont voice slots in use at once, read 4 times a second. |
| `buses` | Optional send buses (3 to 8) with an effect. |
| `drawn` | Frames drawn. A still screen is not redrawn. |
| `frame_median_ms`, `frame_worst_ms` | Time to draw a frame, without the wait for the display. `null` with no frame. |
| `screen` | The screen on show, or `TABLETOP`. |
| `tabletop` | TABLETOP devices by kind, for example `{"BOOM":1,"ACID":2}`. |

## What is never in a record

No device or install identifier. No song, instrument, file or folder name. No path, user name or IP
address. Text in a record comes from fixed lists in the code, or is the commit, the platform or the
model. The model keeps only letters, digits, spaces and `. _ ( ) + -`, 40 at most.

The server still sees the sender's IP address, as with any request. A browser also sends its own
`User-Agent` and `Origin` headers. The other builds send `User-Agent: TranceTracker`.

## Storage and sending

- File: `perf-log.jsonl`. Android: the app's private files. Desktop and handhelds: the app's data
  folder. Web: the browser's storage for the page.
- 512 KB at most. The oldest records go first.
- Handhelds write the file every 5 minutes, on leaving, and never more often: a write to an SD card
  can be heard. A handheld that is switched off loses up to 5 minutes.
- `POST <TT_PERF_URL>/perf`, `Content-Type: text/plain`, body JSON lines, 256 KB at most.
- First after 60 s, then every 5 minutes. After a full batch, again after 10 s.
- A 2xx answer deletes the lines sent. Anything else keeps them. Nothing is shown.
- A batch whose answer is lost is sent again, so the server can get a line twice.
- No password or token.

## The server address

`TT_PERF_URL` is read at build time, from the environment or `-DTT_PERF_URL=...` (CMake). The
workflows pass the repository variable of that name. It is not in the source. Empty: nothing is sent.
The release workflow does not pass it, so a release sends nothing.

| Build | Sends over |
|---|---|
| Android | `http://` and `https://`. The build has the INTERNET permission only if the address is set, and allows cleartext only for `http://`. |
| Web | `fetch`. The server must answer with `Access-Control-Allow-Origin`. A page served over `https://` cannot send to `http://`. |
| Linux, macOS, handhelds | `http://` only. |
| Windows | Nothing. The log stays on the device. |
