# RuTube porting plan

This fork is being adapted from WiliMini into a native RuTube client for PSP.
The port must preserve the existing PSP networking, UI, storage, and decoder
lifecycle instead of replacing the application with a web view or a proxy hosted
on another device.

## Current baseline

The current application is still Bilibili-oriented:

- `SearchService` returns Bilibili's `VideoItemSearchResult` type.
- Search requests are sent through `BilibiliApi` and Bilibili endpoint constants.
- `VideoCard`, detail navigation, playback lookup, and parts of the UI use
  Bilibili identifiers and response models.
- The PSP player is a separate subsystem. It has strict input, seek, cancellation,
  and cleanup requirements documented in `decoder/README.md`.

Changing only the search URL is therefore not a complete port: a RuTube result
cannot safely be treated as a Bilibili `bvid`.

## Porting principles

1. Keep provider-specific HTTP and JSON parsing out of UI code.
2. Introduce provider-neutral video identity and metadata before switching the
   search screen. A video ID must retain its provider namespace.
3. Keep the existing Bilibili implementation isolated until the RuTube path is
   complete; do not break the upstream-compatible code while migrating.
4. Treat undocumented RuTube endpoints as unstable. Validate response status,
   JSON shape, pagination, missing fields, and redirects; do not assume an
   endpoint or field remains available.
5. Do not log cookies, authorization headers, or other session data.
6. Never claim playback support until the actual RuTube media format has been
   checked against the PSP FFmpeg build and the player's source/seek contract.

## Milestones

### 1. Read-only search

- Add a RuTube API client using the existing `HttpClient` transport and error
  model.
- Add a small, defensive JSON adapter for public video search results.
- Normalize title, author, thumbnail, duration, and the opaque RuTube video ID
  into provider-neutral application data.
- Add host-side parser tests using sanitized response fixtures.
- Keep pagination bounded and avoid retaining full response bodies longer than
  needed on the PSP.

### 2. Video details

- Resolve a RuTube video ID to title, description, duration, and available
  metadata.
- Make navigation and the detail screen consume provider-neutral models.
- Return a clear unsupported/error state when a field or media type is absent.

### 3. Playback investigation and integration

- Inspect the actual playback response and redirects for representative public
  videos before implementing a resolver.
- Determine whether the service supplies a direct, seekable MP4 or an HLS/DASH
  playlist. Do not assume HLS is supported merely because FFmpeg is present.
- Compare the resulting stream with the configured PSP FFmpeg protocols,
  codecs, audio formats, and the player's seekable-source requirements in
  `decoder/README.md`.
- Implement bounded buffering, cancellation, cleanup, and explicit unsupported
  format errors. Preserve the existing decoder and Media Engine lifecycle.

### 4. PSP validation

- Build with the repository's pinned PSP toolchain and dependencies.
- Run parser and host-side tests first, then PPSSPP checks where applicable.
- Test on PSP-3000 with the intended custom firmware only after a package builds.
- Report emulator and physical-device results separately. A successful compile
  is not proof of working RuTube playback.

## Implementation status (feature/rutube-provider)

- [x] Added `RutubeVideo`, `RutubeSearchRequest`, and `RutubeSearchPage` as
  provider-neutral search data types.
- [x] Added `RutubeSearchService` using the existing `HttpClient`, with bounded
  pagination, URL encoding, spill-file JSON parsing, and defensive field checks.
- [x] Added a host-side parser test and registered it in `tools/test-host.sh`.
- [x] Registered the adapter source in the client CMake target.
- [ ] Connect the adapter to the search UI and replace Bilibili-specific card
  identity/navigation with an explicit provider-aware route.
- [ ] Add detail lookup and validate real response fixtures from RuTube.
- [ ] Implement and validate a seekable MP4 playback resolver for PSP.

The adapter is intentionally not wired into the visible search screen yet.
Its endpoint is undocumented and the returned schema must be verified against
live responses before enabling it. Playback remains disabled for RuTube until
the media resolver and PSP format compatibility have been verified.


## Current integration status

The search screen now exposes RuTube as a fourth search source alongside the three
existing Bilibili search categories. Switching to RuTube uses the dedicated
`RutubeSearchService`; results are converted to `VideoCard` values with
`VideoProvider::Rutube` and a separate opaque `providerId`. The RuTube ID is
never copied into `bvid`.

Provider identity is used for result deduplication and thumbnail-cache keys.
RuTube thumbnail URLs are passed through without Bilibili-specific URL rewriting.
Selecting a RuTube result currently reports that detail viewing/playback is not
available; it does not issue a Bilibili detail or playback request.

The focused host workflow checks compilation and parsing of the RuTube search
adapter. It does not compile the PSP application or establish that the
undocumented RuTube endpoint is currently stable. Playback remains a separate
future task requiring inspection of RuTube stream formats and PSP decoder
compatibility.
