# RuTube porting plan

This fork is being adapted from WiliMini into a native RuTube client for PSP.
The port must preserve the existing PSP networking, UI, storage, and decoder
lifecycle instead of replacing the application with a web view or a proxy hosted
on another device.

## Current baseline

The current application is still Bilibili-oriented:

- The original `SearchService` returns Bilibili's `VideoItemSearchResult` type.
- Bilibili detail and playback paths still use Bilibili endpoint constants and
  response models.
- `VideoCard` now carries an explicit provider and a provider-specific opaque ID,
  but legacy detail/history/playback models still contain Bilibili fields.
- The PSP player is a separate subsystem with strict input, seek, cancellation,
  and cleanup requirements documented in `decoder/README.md`.

Changing only the search URL is therefore not a complete port: a RuTube result
cannot safely be treated as a Bilibili `bvid`.

## Porting principles

1. Keep provider-specific HTTP and JSON parsing out of UI code.
2. Preserve provider namespaces in video identity; never map a RuTube ID to
   `bvid`.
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
- [x] Connected the adapter to the search UI as a fourth source, with separate
  provider identity, deduplication, and native thumbnail URL handling.
- [ ] Add detail lookup and validate real response fixtures from RuTube.
- [x] Add an isolated playback-options metadata resolver and host tests for response validation and format classification.\n- [ ] Verify a returned MP4 is seekable, codec-compatible, and safe to expose through the PSP random-access source before enabling playback.

## Current integration status

The search screen exposes RuTube as a fourth search source alongside the three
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
undocumented RuTube search endpoint is currently stable.

## Playback feasibility findings

The existing PSP decoder is not a generic URL player. Its documented input is a
seekable local MP4 or a host-provided random-access source. The configured media
pipeline is limited to H.264 video and AAC audio, with 8-bit 4:2:0 video and
device-specific resolution limits. The current Bilibili range-playback adapter
also accepts separate video and audio media URLs; it is not a provider-neutral
single-file MP4 resolver.

The public RuTube player documentation describes an embedded web player controlled
through browser messaging. That interface is not directly usable by this native
PSP UI. Public extractor implementations also show that playback metadata can
contain a mixture of HLS playlists and other balancer formats; the presence of a
URL alone does not establish that it is a seekable MP4, that its codecs match the
PSP build, or that byte-range requests work reliably.

Consequently, the next playback change must not simply pass a RuTube URL into
`BiliMediaUrl` or the Bilibili API path. A safe implementation needs a separate
RuTube resolver and a source adapter that can verify the actual container,
video/audio codecs, dimensions, byte-range behavior, redirects, and cancellation
semantics. If the service only exposes HLS/DASH or an embed player for a given
video, the client must report that format as unsupported rather than trying to
bypass the official player or any access controls.

No live RuTube playback response has been validated in this port yet. No
RuTube playback support, PSP package, or physical-device result is claimed.

## References

- [RuTube Player JS API (archived upstream documentation)](https://github.com/rutube/RutubePlayerJSAPI)
- [yt-dlp RuTube extractor](https://github.com/yt-dlp/yt-dlp/blob/master/yt_dlp/extractor/rutube.py)
- [PSP decoder contract and supported media formats](../decoder/README.md)


### Existing PSP range transport review

A review of `client/bilibili.c` confirms that the repository already has a
bounded random-access HTTP source (`BiliRangeStream`). It uses a fixed-size
ring buffer, a dedicated PSP worker thread, cancellation/power-generation
checks, response-header parsing, and resume requests. This is useful
infrastructure, but it is not currently a safe RuTube adapter:

- Its HTTP request headers and referer are hard-coded to Bilibili
  (`Origin: https://www.bilibili.com` and the Bilibili referer).
- Its public playback entry point takes a `BiliVideo` plus separate video and
  audio `BiliMediaUrl` values, and hands off two independent sources.
- The current RuTube resolver classifies candidate URLs, but does not establish
  that a candidate is a progressive MP4, that it contains compatible H.264/AAC
  tracks, or that the CDN honors byte-range reads after redirects.
- The range response parser currently stores total size and offsets in
  32-bit unsigned fields; that assumption should be revisited before treating
  it as a general media transport.

Therefore the existing range code must not be called with fabricated
`BiliVideo` values or RuTube URLs as a shortcut. The next implementation step
is to extract a provider-neutral range source with explicit request-origin /
referer policy and 64-bit range metadata, then test it independently with
synthetic 206, 200-at-zero, malformed `Content-Range`, 416, redirect, and
cancellation cases. Only after a real public RuTube candidate has been
independently verified as seekable and codec-compatible should the PSP player
receive it. This review does not enable playback.


### Range protocol hardening (in progress)

- [x] Added a strict, host-testable parser for satisfied `Content-Range`
  values using 64-bit intermediate arithmetic. It rejects malformed ranges,
  integer overflow, reversed intervals, and totals that do not exceed the
  final byte offset.
- [x] Wired the strict parser and response validator into the existing PSP
  range transport. The current transport now rejects invalid 206 offsets and
  accepts a 200 fallback only for the initial request. An HTTP 416 is no longer
  treated as success by itself; completion still requires the known stream end.
- [x] Added host tests for valid 206 responses, offset mismatches, initial 200
  fallback, invalid non-zero 200 fallback, malformed ranges, and integer
  overflow. Registered them in the host test script and focused GitHub Actions
  workflow.
- [x] Focused host tests pass in CI (run #10). The helper is a
  protocol-hardening step, not yet a provider-neutral RuTube source.
- [ ] Run the complete host test suite and verify the PSP build.
- [ ] Remove Bilibili-specific request headers/referer from the generic
  transport only as part of an explicit provider-neutral refactor; the
  existing range downloader still sends Bilibili Origin/Referer and must not
  be used directly for RuTube.


The focused host workflow passed on commit
`5b1812609b0327da9b70b90f2bac5d2e990512e2` (run #10). This confirms the
range protocol unit test, RuTube search test, and playback metadata test compile
and pass on Ubuntu. It does not compile the PSP target or validate a live media
stream.


### Follow-up review and fixes

- [x] Fixed the host test script's malformed shell line continuations for the
  HTTP range test and playback metadata test.
- [x] Added the RuTube playback metadata test to the full host test script.
- [x] Expanded pull-request path filters so changes to the PSP range transport
  and host test script trigger the focused workflow.
- [x] Tightened HTTP 416 handling: a 416 response alone is not proof of EOF;
  the transfer must already have reached its known stream length.
- [ ] Re-run the full host suite and the focused workflow after these fixes.


### Search identity validation

The public RuTube video API examples use 32-character hexadecimal video IDs.
The search adapter now validates this identifier shape before exposing a result,
matching the playback-options resolver's accepted ID format. The search test
fixture now uses a valid 32-character ID and includes a malformed ID that must
be discarded. This prevents results that can never be resolved by the current
playback metadata service from appearing as selectable RuTube videos.
