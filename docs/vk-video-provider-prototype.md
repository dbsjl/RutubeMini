# VK Video provider prototype

This branch contains an isolated provider prototype; it does not replace the RuTube
screens or wire VK into the PSP UI yet.

## What is implemented

- Search through the documented VK API method `video.search`.
- Video details through `video.get`.
- Extraction of direct HTTPS `mp4_*` variants (preferring 480p, then 360p,
  then 240p; higher resolutions are retained as fallbacks).
- Unit coverage with deterministic API response fixtures.

## Important constraints

Both API methods require a VK **user access token** according to VK's current
API schema. The application does not yet implement VK OAuth or token storage,
so this prototype cannot be used by end users until an approved authorization
flow is designed and implemented. Do not hard-code a token in the client.

The API schema describes `files.mp4_240`, `files.mp4_360`, and other MP4
fields, but the server may omit `files` depending on authorization, video
availability, or account permissions. HLS is deliberately not treated as MP4.
A successful metadata parse is not proof that a returned URL is playable on PSP;
the stream must still be validated on hardware.

## Source of API contract

The request/response shape is based on VKCOM's public API schema:
https://github.com/VKCOM/vk-api-schema/blob/master/video/methods.json
https://github.com/VKCOM/vk-api-schema/blob/master/video/objects.json
