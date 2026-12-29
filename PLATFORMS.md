# Platform status

The current result of each platform is the artifact `platform-status` (`status.json`) of the newest CI
run, and the summary of that run. This file holds the same rows. CI cannot write to the repository, so
the result columns here are not updated by CI.

| platform | build | tests | device | note |
|---|---|---|---|---|
| Android arm64-v8a | see status.json | see status.json | not run | bench gate runs on an arm64 VM |
| Android x86_64 | see status.json | see status.json | not run | engine smoke run |
| Linux handheld PortMaster aarch64 | see status.json | see status.json | not run | engine smoke run under qemu |
| TrimUI Brick / Smart Pro (NextUI) | see status.json | see status.json | not run | same binary as PortMaster |
| Miyoo Mini / Mini+ (armhf) | see status.json | see status.json | not run | SDL2 fork upstream is gone (404 when checked 2026-12-29); 128 MB limit not tested |
| Linux desktop x86-64 | see status.json | see status.json | not run | engine smoke run |
| Windows x86-64 | see status.json | see status.json | not run | engine smoke run |

## Meaning of the columns

| column | meaning |
|---|---|
| build | the platform's build or package script ran to the end in CI |
| tests | the check named in `note`. No unit tests exist in this repository |
| device | a run on real hardware. It stays `not run` until a person runs the platform on a device |

## Failing and non-failing checks

Only the check `Pixel 8 Pro` can fail a run: the Android arm64 APK build, and the standard-load bench
within budget (`tools/bench/devices.json`). Each other job passes even when its build fails. It shows a
warning, and `status.json` holds the true result.

## How this file is kept true

1. The `status` job of `.github/workflows/ci.yml` writes `status.json` from the step results.
2. The same job warns if a platform in `status.json` has no row here.
3. A person who changes a platform, a note or a `device` result edits this file and
   `tools/ci/status.py` in one commit.
