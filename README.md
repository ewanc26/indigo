<p align="center">
  <img src="docs/logo.svg" alt="Indigo" width="420">
</p>

<p align="center">
  <a href="https://github.com/ewanc26/indigo/actions/workflows/ci.yml"><img src="https://github.com/ewanc26/indigo/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
  <a href="https://github.com/ewanc26/indigo/releases/latest"><img src="https://img.shields.io/github/v/release/ewanc26/indigo?sort=semver" alt="Latest release"></a>
  <a href="LICENSE"><img src="https://img.shields.io/github/license/ewanc26/indigo?label=licence" alt="AGPL-3.0"></a>
  <a href="https://github.com/sponsors/ewanc26"><img src="https://img.shields.io/github/sponsors/ewanc26?logo=githubsponsors&logoColor=white&label=sponsors" alt="Sponsor"></a>
  <a href="https://liberapay.com/ewanc26/"><img src="https://img.shields.io/badge/Liberapay-A60000?logo=liberapay&logoColor=white" alt="Liberapay"></a>
</p>

# Indigo

A native Bluesky client for the Nintendo 3DS.

**Version 0.21.0**

Indigo exists because apparently making a Wii U post to Bluesky was not enough.

After forcing a PowerPC tri-core console to participate in the modern social
web with [Cobalt](https://github.com/ewanc26/cobalt), I decided that the next
reasonable target was a Nintendo 3DS: another machine with absolutely no
business being a Bluesky client.

The goal is the same kind of hardware-first absurdity, but the implementation
is deliberately different. Indigo is **not a port** of Cobalt. I am designing
it around the 3DS's own hardware, input model and two-screen layout.

The project uses [Wolfram](https://github.com/ewanc26/wolfram), my C AT Protocol SDK, for protocol functionality. Indigo is scoped to the Bluesky app, not general AT Protocol use; accounts on custom PDSes are supported.

The mark is an indigo bunting on a twig, a small songbird named after the dye. It is drawn by [tools/gen_logo.py](tools/gen_logo.py), which also makes the Homebrew Menu icon from the same shapes.

## Status

**0.7.0** ([tag](https://github.com/ewanc26/indigo/releases/tag/v0.7.0)) lets Indigo update itself: More, then "Check for updates" (see below), and browser sign-in now goes through Wolfram's pairing client, so a sign-in node that has forgotten the pairing is reported at once rather than after nine minutes. It builds against Wolfram v0.27.0. None of 0.7.0 has been run on an emulator or a console yet.

**0.6.0** added who liked or reposted a post (from the post menu), kept an unsent draft across restarts, made the text-size setting apply to post bodies, and gave Indigo its own Homebrew Menu icon.

On top of **0.5.0**'s full-size image viewer (the `Image` button, or ZR on a New 3DS), muted words and hide-reposts in the home timeline and custom feeds, and search results that page in as you scroll, up to sixty entries.

And **0.4.0**'s browser-based OAuth sign-in through a hosted pairing node -- the PDS handles the password and MFA, and Indigo never sees either -- post images, link cards, an alt-text setting, timelines with paging, threads, profiles, notifications, compose with replies and quotes, text-only threads of up to eight posts, QR link sharing, likes and reposts, private bookmarks with their own paged screen, actor and post search, curated lists, saved custom feeds, mute and block, muting a conversation from its thread screen, and editing your own display name and bio.

Unreleased builds also let you report a post or an account from More: choose a standard reason, then confirm with Send report; Cancel or B sends nothing, and the success line waits for the service's answer. The action is absent on your own posts and account.

Unreleased builds add saved composer drafts: Save draft keeps one text post and its reply/quote context in `drafts.dat` (up to eight), Drafts on the More menu lists them, A resumes one into the composer, and Y twice deletes it. They are local, survive restarts and are never sent or queued on their own.

Unreleased builds also let you create and manage lists: X on Lists starts one, Y edits it, A edits the name or description, Left/Right changes its purpose, and Y saves; on a list's members Y adds an account and X twice removes one. Nothing is written until the service accepts it, and existing browsing and paging are unchanged.

Unreleased builds also open starter packs from a recognized pack link in More. The top screen reads the pack's name, creator, description and counts; the bottom lists its suggested accounts and included feeds. Members page from the pack's list, a member opens their profile, a feed opens on Home, and Back returns to the post. Creating or sharing a pack is not part of this pass.

Each release is a tag on this repository with the `.3dsx` attached. The changelog is in [CHANGELOG.md](CHANGELOG.md), the design decisions and their reasons in [AGENTS.md](AGENTS.md), and open work in the [issue tracker](https://github.com/ewanc26/indigo/issues).

| Check | State |
|---|---|
| Host unit tests, warnings-as-errors sweep, snapshot renderer | verified on the host: 5430 checks, 0 failures, with AddressSanitizer and UBSan, and a warnings-as-errors sweep over every host-portable source. `make test` raises its own stack limit, because the suite peaks well past the default shell's 8MB |
| TLS to the real service with the bundled CA roots | emulator-verified in Azahar: handshake to `https://bsky.social` succeeds and the server's rejection of a bogus login shows as "Wrong handle or app password." ([screenshot](docs/screenshots/m2-azahar-signin-error.png)) |
| Sign-in to a custom PDS (eurosky.social), session save, resume on restart, sign-out | emulator-verified in Azahar: signed in, session saved, relaunch resumed it without credentials, Sign out deleted the session file and returned to the sign-in screen ([signed out](docs/screenshots/m3-emulator-signed-out.png)) |
| On-screen keyboard (swkbd) entry | **not verified** in the emulator (credentials were supplied by the dev autofill file) |
| Timeline model, wrapping, link spans, selection, paging triggers, like/repost state | verified on the host; both screens rendered by the host snapshot renderer ([top and bottom](docs/screenshots/m3-snapshot-timeline.png), [scrolled](docs/screenshots/m3-snapshot-timeline-scrolled.png)), which are **not emulator output** |
| M3 build boots in Azahar | emulator-verified: the sign-in screen still renders ([screenshot](docs/screenshots/m3-azahar-boot.png)) |
| Timeline fetch, paging, reload, like, unlike, repost, unrepost against the real service | emulator-verified in Azahar on the live account: first page, a second page (26 posts, [screenshot](docs/screenshots/m3-emulator-paging.png)), reload, and like/unlike and repost/unrepost with the counts moving by one each way ([liked](docs/screenshots/m3-emulator-liked.png)); every like and repost was undone afterwards |
| Thread fetch, profile fetch, notifications fetch, compose of a post, a reply and a quote | emulator-verified in Azahar against the live account: `indigo.log` on the virtual SD records `thread: 2 posts`, `notifications: 30` and `published (mode 0)`, `(mode 1)` and `(mode 2)` |
| More menu built from the post being read, with its facet targets, scrolling, and choosing a mention to open that profile | verified on the host (including label text, payload, scrolling bounds, out-of-range facet ranges and the touch/action mapping); both screens rendered by the host snapshot renderer ([facet targets](docs/screenshots/m4-snapshot-menu-facets.png), [scrolled](docs/screenshots/m4-snapshot-menu-facets-scrolled.png)), which are **not emulator output**. The menu itself was opened in the emulator and both screens rendered ([more menu](docs/screenshots/m4-azahar-more-menu.png)), though the capture cannot be read back here to confirm which post's targets it listed |
| M4 build boots in Azahar and renders both screens | emulator-verified: `make run-emu` builds, launches, resumes the saved session and fetches a page; the top screen shows the selected post and the bottom screen the touch list ([both screens](docs/screenshots/m4-azahar-home.png)) |
| Every control is hinted exactly once, and no text, rect or image runs off a screen | verified on the host: a test walks both display lists for every screen and fails if a button glyph is hinted on both displays, or if any text, rect or image exceeds its canvas |
| Avatars and the image pipeline behind them | verified on the host (2659 checks): the decoded-image cache's claim/publish/fail/evict rules, its byte budget, the per-slot generation that drops a result whose slot was reused, its refusal to evict anything still in flight, and that a row with no avatar emits no image command at all. Avatars are drawn on every row that has a person in it. The decode path itself — Wolfram's `wf_image_decode_rgba` — is verified by Wolfram's own suite, and both backends draw the same per-URL tinted placeholder for an image that has not arrived yet. **emulator-verified in Azahar** (a signed-in session on this Mac): the avatars of the account's timeline are fetched, decoded and drawn, after four bugs only running it showed: 130-byte avatar URLs were cut to the 128-byte buffer (the CDN answered 400), a URL with no format comes back as WebP which the decoder cannot read, stb_image's thread-local state crashed the loader thread on the first decode (fixed in Wolfram), and the texture was copied in without being tiled. Not run on a real 3DS |
| Post images and link cards | verified on the host: a post's image is drawn in a box of the shape the server declared — six ratios including portrait and panorama, fitted inside the band on both axes, which is what a `1:3` panorama and a square both need — and the post's text gives up three of its five lines to make room. A link card is a surface with the title, the URI and the site's own picture; the title and URI are kept inside the card, and the picture takes its width from the title's. An embed that cannot be drawn falls back to the one-line note, and an embed with no URL draws nothing rather than an empty box. **not emulator-verified**: no Azahar here |
| Alt text | carried on every image post (`indigo_post.embed_alt`) and drawn when the `Image alt text` setting is on, which is off by default: alt text is written for a screen reader, and a reader looking at a photograph does not also want its description. It takes as many lines as it needs out of the bottom of the band -- one sentence costs one line -- and the picture is fitted into what is left, down to a floor of 30px, so turning it on never turns the picture into a line. Persisted in the settings file, version unchanged: a file without the key takes the default |
| The full-size image viewer | verified on the host: the viewer opens only from a post that has a picture -- a link card, a quote, a post with no embed and an image post with no URL all refuse -- and from the timeline, the thread and a post result, in each case opening the *selected* post and copying it rather than pointing at it, because the list it came from keeps paging. The picture is drawn fitted inside the top screen and centred, for a portrait, a landscape, a square and a declared nothing. The description follows the alt-text setting; a post of four photographs says `1 of 4 images.`; a picture with no description says so. Only `Close` is a control, so a thumb resting on the screen cannot close it. The button follows the selection, takes the status line's slot, and does not overlap the title or `Back`. **not emulator-verified**: no Azahar here, and the decode-at-the-viewer's-size path (`indigo_media_forget` then a fresh claim) has not been seen on hardware |
| Decoded image memory | bounded by construction: 24 slots, a 1.5MB total budget, a 96px avatar decode cap, a 400px thumbnail cap and a 256KB download cap, checked before anything is allocated. The budget holds about five full-size thumbnails; at the thumbnail cap all 24 slots would be ~6MB, so the budget is the real bound. The GPU side is bounded too: twelve textures and 2MB, because a texture is power-of-two padded and a full-size photograph is a 512x512 where an avatar is a 128x128. The 3DS build grows by 112KB of code, which is stb_image's decoder |
| Real hardware | never run |

Sign-in has two flows, and the second is not a replacement for the first. With an app password, it takes a service URL (default `https://bsky.social`), a handle and the app password, and follows the account's PDS; that is the one I have run on an emulator. With an empty password it starts browser sign-in through the shared Wolfram OAuth node at `https://oauth.croft.click` (also used by Platinum and Cobalt, run in the croft stack behind cloudflared), and then the service URL has to be that node, because bsky.social does not serve the pairing calls. While it waits, the top screen shows the pairing address as a QR code and the bottom screen shows the address and pair code. The pairing flow has not been run on an emulator or hardware, and no phone has scanned the code from a console. App passwords are now labelled legacy, but still work and nobody is signed out. OAuth running on the console itself is not possible yet; [docs/OAUTH.md](docs/OAUTH.md) says why. The state of every feature against Cobalt is in [docs/PARITY.md](docs/PARITY.md). The session is saved to `sdmc:/3ds/indigo/session.dat` as plaintext: the SD card has no permissions, and an obfuscation key stored beside the file would be false comfort. Anyone who can read the card can use the session. Use an app password, never your main password. Logs go to `sdmc:/3ds/indigo/indigo.log` and never contain tokens or passwords.

Indigo can update itself from this repository's releases: More, then "Check for updates", shows the version and asks before it downloads anything. It checks the download against the size and SHA-256 the release states, keeps your old build until the new one has started, and finishes or undoes an interrupted update when it starts. Each release's `update.json` is signed with a key only the release workflow holds, and Indigo refuses a release that is not signed with it (releases up to 0.7.0 are unsigned). None of this has been run on an emulator or a console yet; if it does not work for you, copy the new `indigo.3dsx` over the old one. The design, and what I checked to arrive at it, is in [docs/UPDATE.md](docs/UPDATE.md).

Development and verification happen on the host and on an emulator; nothing here has been tested on real 3DS hardware. Sound, sleep and the HOME menu are untouched. The Homebrew Menu icon is new and has not been seen on an emulator or a console yet.

### Emulator sign-in autofill

`make DEV_AUTOFILL=1` builds a binary that reads `sdmc:/3ds/indigo/autofill.txt` (`service=`, `handle=`, `password=` lines) and submits it, so the form can be exercised without the keyboard. It is for the emulator only and is never part of a normal build. Delete the file afterwards.

## Architecture

```
src/
├── main.c        libctru lifecycle and frame loop
├── app/          application state and navigation
├── gfx/          platform-neutral display lists (canvas)
├── ui/           layout (pure) and citro2d/citro3d backend
├── input/        buttons, sticks and touchscreen
├── atproto/      Wolfram-backed protocol integration
├── media/        image cache and fetch/decode worker
├── store/        settings, session and draft files on the SD card
├── update/       self-update swap and recovery
└── util/         logging and small helpers
```

The renderer is GPU-backed rather than console-only.

The top screen is the primary reading surface. The bottom screen is the interaction surface. Touch is an enhancement; important actions must remain usable through physical controls. The 3DS touchscreen can only reach the bottom screen, which is why nothing is opened by tapping the picture itself: every control is on the interaction surface, and where a button has no key left for it -- the viewer, on a screen whose twelve buttons are spoken for -- it takes a New 3DS one and the touchscreen covers the rest.

## 3DS platform model

Indigo is a normal 3DS homebrew application, not a desktop application wrapped for the console.

Platform code should use libctru for:

- application lifecycle;
- HID;
- graphics/system services;
- SDMC storage;
- 3DS-specific facilities.

citro3d/citro2d provide the GPU-backed rendering layer. Wolfram provides the protocol implementation and, once integrated, the transport stack.

Do not introduce SDL merely to make Indigo resemble Cobalt. A 3DS-specific application is the point.

### TLS and certificates

HTTPS goes over TLS 1.2, using curl and devkitPro's mbedTLS (2.28.8 when last checked, 25 December 2026). The roots Indigo trusts are a short list in [`tools/make_cabundle.py`](tools/make_cabundle.py), shipped as `romfs/cacert.pem`. Each operator on that list has at least one P-384 or RSA 3072+ root, so servers that move off P-256 certificate authorities still have a root to chain to, as long as they stay with one of those operators. That mbedTLS build has P-384, SHA-384 and RSA enabled. `make test` checks the bundle's format, names and key strength, not where the certificates came from, and it does not test a handshake.

**Rebuilding the bundle currently stops.** Mozilla's list of 3 December 2026 no longer has `DigiCert Global Root CA` or `GTS Root R2`, which the committed bundle still trusts. The script writes nothing until it is decided whether to drop them ([#163](https://github.com/ewanc26/indigo/issues/163)).

**Known limit:** there is no TLS 1.3 and no post-quantum (ML-KEM) key exchange in that mbedTLS build, so neither does Indigo. A server that required either could not be reached.

## Cobalt relationship

Cobalt and Indigo share the same broad goal: putting native Bluesky clients on hardware that was never designed for Bluesky.

They do not share an application implementation.

Cobalt is built around Wii U-specific facilities such as WUT, SDL2, the GamePad and Aroma. Indigo instead uses libctru, citro2d/citro3d, the 3DS's two physical screens, buttons, Circle Pad and touchscreen.

Wolfram is the shared protocol layer between them because the protocol layer should not need to know which Nintendo console is running the client.

## Installing

Indigo's Universal-DB listing is prepared and waiting on its pull request ([docs/UNIVERSAL-DB.md](docs/UNIVERSAL-DB.md) covers the process). Once it is merged, Universal-Updater can install Indigo and will pick up each new release from then on. Until then, copy `indigo.3dsx` from the [latest release](https://github.com/ewanc26/indigo/releases/latest) to the SD card.

Either way the file runs from the Homebrew Menu. Universal-Updater installs it flat:

```
sdmc:/3ds/indigo.3dsx
```

A manual install can use the application bundle layout instead:

```
sdmc:/3ds/indigo/indigo.3dsx
```

The Homebrew Menu recognises the bundle as an application and uses the embedded SMDH metadata for its name, description and icon. Run one copy, not both. Whichever is running, Indigo's own updater replaces the file it was launched from, and Universal-Updater replaces the flat copy it installed. A CIA target is not part of the current project scope.

For development, the Homebrew Menu's 3dslink/netloader path can also be used when the console and development machine have working network connectivity.

## Using

Indigo starts on the sign-in screen; [Status](#status) covers the two ways in. After that the top screen is for reading and the bottom screen is for doing, and every screen's bottom half names its own controls. The ones that mean the same thing everywhere:

| Control | Does |
|---|---|
| D-pad or Circle Pad, up and down | move the selection; hold to keep moving |
| Dragging a finger up or down a list | scrolls it a row for every row's height dragged; a tap still selects |
| L and R (C-Stick up and down on a New 3DS) | a page up or down |
| A | open or confirm |
| B | back |
| Y | like the selected post |
| X | repost the selected post |
| SELECT | reload; in compose, add or remove a picture |
| START | quit to the Homebrew Menu |
| ZR (New 3DS) | open the selected post's picture |
| Touch | the buttons on the bottom screen |

Credits, at the bottom of the More menu, lists the repositories behind the stack — Cobalt, Indigo, Wolfram, Platinum and Channel Blue — with every address printed in full on the top screen. Nothing on it is a button: the 3DS cannot open a browser, so an address is there to read and type elsewhere. B returns to where More was opened.

![Credits](docs/screenshots/credits.png)

## Building

### Requirements

Indigo targets real Nintendo 3DS hardware through the normal homebrew development stack:

- devkitPro/devkitARM
- libctru
- citro3d
- citro2d
- the required 3DS portlibs
- a sibling checkout of [Wolfram](https://github.com/ewanc26/wolfram) built for 3DS

The official devkitPro 3DS examples and package set are useful references for keeping the project aligned with current homebrew tooling.


Build Wolfram for 3DS first:

```sh
git clone https://github.com/ewanc26/wolfram ../wolfram

cd indigo
make wolfram-3ds   # runs Wolfram's own CMake toolchain file for 3DS
make
```

Indigo looks for Wolfram at `../wolfram/build-3ds` by default. Set `WOLFRAM_ROOT` and `WOLFRAM_BUILD` to override those paths.

### Build targets

| Command | Purpose |
|---|---|
| `make` | Build the 3DS application |
| `make wolfram-3ds` | Build the sibling Wolfram checkout for 3DS |
| `make run` | Print the SD-card installation path |
| `make run-emu` | Build, then launch the `.3dsx` in an emulator (`EMU=` selects it) |
| `tools/emu-shot.sh FILE.3dsx` | Screenshot the emulator window on macOS (see [Capturing the emulator window](#capturing-the-emulator-window)) |
| `make test` | Host unit tests (ASan + UBSan, warnings are errors), then the certificate bundle check (`python3` and `openssl`); no devkitARM needed |
| `make warnings` | Warnings-as-errors sweep of every host-portable source |
| `make snapshots` | Render PNGs of both screens to `build-host/snapshots/` |
| `make e2e` | Host end-to-end against a mock PDS (needs a host Wolfram build); drives the real session worker |
| `make clean` | Remove generated build output |

### When `make` misses a change

`make` compares modification times at one-second granularity. The filesystem
stores nanoseconds, but the comparison does not use them: a source file 1ms
newer than its object does not trigger a rebuild, while the same file 1.1s
newer does. So a source saved in the same second as the object that should
replace it is treated as up to date.

The symptom is a link error naming functions that are plainly defined and
compiled in the very file you just edited:

```
/opt/devkitpro/devkitARM/lib/gcc/arm-none-eabi/16.1.0/../../../../arm-none-eabi/bin/ld: main.o: in function `handle_events':
undefined reference to `indigo_app_set_query'
```

The object was never recompiled, so this is a stale object rather than a
missing definition. Confirm it before changing any code:

```sh
ls -la build/app.o src/app/app.c      # equal or object-newer means stale
make clean && make                    # or: touch the source, if the tree is otherwise clean
```

It is easy to hit after a build that failed partway through, or when a save
and a build land in the same second.

### Emulator

```sh
make run-emu                                  # Azahar at ~/Applications/Azahar.app
make run-emu EMU=/path/to/citra               # Citra or Lime3DS as fallbacks
```

Azahar keeps its virtual SD card at `~/Library/Application Support/Azahar/sdmc` on macOS (the `sdmc:` root; Indigo writes `3ds/indigo/indigo.log` and `session.dat` there). Its own log, including the font warning below, is at `~/Library/Application Support/Azahar/log/azahar_log.txt`.

Emulator results are emulator-verified only. TLS, certificates and DNS can behave differently from hardware, and emulator performance must never drive tuning. The 3D slider, sleep and the Home menu are left to the hardware pass.

One font caveat is worth knowing before trusting any screenshot: Azahar has no 3DS system shared font and logs `Shared Font file missing. Loading open source replacement from memory` on every launch. Indigo draws with the 3DS system font, so glyph coverage and advance widths in an emulator capture are Azahar's substitute, not the console's. Layout and behaviour can be checked in the emulator; text metrics cannot.

#### Capturing the emulator window

Azahar has no `--screenshot`, and `--dump-video` writes nothing on macOS, so a capture has to come from the window itself:

```sh
tools/emu-shot.sh indigo.3dsx                       # -> build-host/emu-shots/shot-<timestamp>.png
tools/emu-shot.sh --out /tmp/az.png --keep indigo.3dsx
```

Three things make this work, each of which is a failure mode worth knowing about:

- **Launch through LaunchServices.** `MacOS/azahar file.3dsx` ignores the argument, never opens a window and sits on its HOME menu. The script uses `open -a`, the same route as `make run-emu`.
- **Wait for the window, and expect ~30s.** Azahar needs roughly half a minute to bring up Vulkan and map its window; there is no output to watch. The script polls, restarts once if no window appears, and captures that window's rectangle.
- **The screen must be unlocked.** With the session at the login window the emulator still runs and still renders — its log shows Vulkan up and the game executing — but it maps no window, so there is nothing to capture. The script checks for this and fails immediately instead of waiting out its timeout.

`Screen Recording` permission is required for `screencapture`, and `Accessibility` for the window lookup; grant both to the terminal running it. Captures are Retina, so a 1706x752 window yields a 3412x1504 PNG.

### Host snapshots

`make snapshots` replays the same display lists the 3DS draws into PNGs without a GPU. Glyphs come from a stand-in font, so text widths are approximate; the emulator is the pixel reference.

### Host end-to-end

`make e2e` builds the real session worker, queue and jobs on the host with a pthread-backed `<3ds.h>`, then signs in and drives group conversations against a mock PDS on `127.0.0.1`. The mock keeps a request count and the last body for each route, so the tests check the createGroup member DIDs and name, the create/getConvo/getConvoMembers order, one join-link request per toggle, and the rename, add, remove and join-request decisions, rather than only the resulting state. Each edit and decision has a 500 before its success; the join link is also failed on create, not just on a toggle. The harness drives a timeline page, a conversation's messages, the inbox, and a reply, and fails each read after a good page to show the last one is kept. It also takes the request inbox through paging, accept, decline and their failures, and starting a conversation from a DID, a handle, an unknown handle, a failed lookup, the account itself and a failed getConvoForMembers. Search, curated lists, list members, muted and blocked accounts, the saved-feed picker, a custom feed's posts and notifications are driven the same way: an empty query, an unknown notification reason, a skipped no-handle actor or no-URI list, a second page asked for by cursor (appending, with the cursor checked in the request), a fresh fetch replacing the last page, a muted word filtering a feed post, and each read failing after a good page. Notifications page too: the second page appends, is not marked seen, a page with nothing new ends the cursor, and a failed page keeps the rows already shown. It needs Wolfram built for the host:

```sh
cmake -S ../wolfram -B ../wolfram/build-host \
  -DWOLFRAM_BUILD_TESTS=OFF -DWOLFRAM_BUILD_EXAMPLES=OFF
cmake --build ../wolfram/build-host -j4 --target wolfram
```

`E2E_WOLFRAM_BUILD` points at a different build directory. This is a host check, not an emulator or hardware result.

### Fonts

There is no bundled font. Indigo draws text with citro2d's default, the 3DS system font (`src/ui/ui.c` creates the text buffer with `C2D_TextBufNew`). citro2d rasterises glyphs into VRAM on demand as text is parsed, so nothing needs preloading, and the buffer holds 4096 glyphs against a worst case of about 500 for the fullest screen.

This is a deliberate choice rather than an omission: post text, display names and biographies are arbitrary Unicode, and the system font is what covers it. A bundled font would trade that coverage for byte-identical text between emulator and hardware, and would carry a licence obligation. If fixed UI labels are ever worth that trade, the font can be loaded from ROMFS at startup with `C2D_FontLoad` and selected per text buffer.

### Releases

`scripts/release.sh [--dry-run] <version>` checks and tags; it does not build or upload anything. It refuses to run unless I am on a clean `main` that equals `origin/main`, there is a non-empty `CHANGELOG.md` section for the version, the host tests pass, and `CI gate` is green on that commit. With `--dispatch` it starts the same workflow through the REST API instead of pushing a tag, and GitHub makes the tag; that is the route where a tag push is refused. The workflow which checks all of that again, builds the `.3dsx` from the tag against the Wolfram release in `wolfram.ref`, writes the update assets, publishes the release with the changelog section as its notes, and checks what GitHub then serves. A tag is never moved; a wrong release gets a new patch.

The devkitPro `3ds_rules` infrastructure produces the `.3dsx` executable and embedded SMDH metadata. Indigo is intended to be launched through the Homebrew Menu.

### Icon

The Homebrew Menu icon is `assets/icon.png` (48x48), and its 24x24 small icon is `assets/icon-small.png`. Both are generated, with `docs/logo.svg`, by `python3 tools/gen_logo.py`, and the CI flow checks fail if the committed files and the script disagree. The Makefile hands both to `smdhtool`, so the small icon is drawn at its own size rather than averaged down from the large one. A `.3dsx` has no banner; a banner belongs to a CIA, which Indigo does not build.

## Contributing

Changes go through a branch and a pull request, and `main` is never pushed to directly. The flow, and the checks that enforce it, are in [CONTRIBUTING.md](CONTRIBUTING.md).

## Licence

Indigo is licensed under the GNU Affero General Public License v3.0. See [LICENSE](LICENSE).

Copyright (C) 2026 Ewan Croft (ewanc26).
