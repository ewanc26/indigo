# Signing in with OAuth on the console

This is the design for AT Protocol OAuth on the 3DS itself, and how far Indigo
has got. It is tracked in [#166](https://github.com/ewanc26/indigo/issues/166).
**Indigo cannot do it yet.** The pairing sign-in through a hosted node (see
[PARITY.md](PARITY.md)) is a different flow.

## Design

- A public client: `authorization_code` and `refresh_token` only, with PKCE,
  PAR and DPoP, as the [specification](https://atproto.com/specs/oauth)
  requires. There is no device grant.
- You type a handle, never a DID. The console finds the account's PDS and
  authorisation server.
- The console makes the PKCE verifier and the DPoP key and sends the pushed
  authorisation request itself. Neither leaves the console.
- The top screen shows the authorisation address as a QR code. You approve on
  your phone.
- The answer comes back through a single-use, short-lived relay that the console
  polls, or you type it in. Without the verifier the code is useless to the relay.
- The console exchanges the code, checks `iss`, `state` and `sub`, and stores
  the refresh token and key. A rotated refresh token is saved before it is used.
- Signing out revokes at the authorisation server, then deletes the local copy
  whether or not that worked.

A public client's session lasts two weeks at most, so you will have to approve
again from time to time.

## What Indigo asks for

[`meta/oauth/client-metadata.json`](../meta/oauth/client-metadata.json) is the
proposed client metadata, to be hosted at its own `client_id` on croft.click.
It is not hosted yet. It asks for no `transition:` scope: one scope for each
call and record type Indigo uses, and `blob:image/*` for picture uploads. The
list was drawn up from the call sites in `src/` and Wolfram v0.57.0, and has
not been tried against a server. A new call needs a new scope here.

## What the card holds

**Anyone who can read the SD card can use the session.** The card has no
permissions, and a key stored beside the file would protect nothing. Signing out
deletes `session.dat` and its `.tmp` and `.bad` copies. If you lose the card,
revoke the session from your account.

## QR readability

The code takes the whole top screen with a four-module white border, dark on
light in every theme. A pairing address draws at several pixels a module; an
address the length of a pushed authorisation request (about 200 characters)
draws at three, which is about 0.8 mm on an XL and 0.6 mm on the smaller
models by the screen sizes. Indigo uses error correction M, or L where that
draws larger modules. macOS's barcode detector reads both host renders. No
phone has scanned a console screen yet.

## Not done

1. Wolfram's OAuth client is not part of its 3DS build (checked at v0.57.0): the
   sources are left out of embedded builds and DPoP signing uses OpenSSL. Indigo
   does not carry its own protocol code, so this comes first.
2. The console clock is local time with no time zone. DPoP proofs need a time
   the server accepts.
3. On-device keys wait for an audit of the 3DS random source to finish.
4. Wolfram's connect timeout is fixed at ten seconds, which may be short for a
   first TLS handshake on an old console.
5. The relay, the callback page and the hosted metadata do not exist yet. What
   you type as the manual fallback depends on them: finishing needs the code,
   state and issuer, not the code alone.
6. Then the Indigo screens: progress, expiry, cancel, manual entry, and revoke
   on sign-out. The session file's 8 KB payload limit needs checking against a
   real session with this many scopes.

The Wii U client does not share Indigo's code. What both can share is Wolfram's
OAuth client and QR encoder, once the client builds for consoles.
