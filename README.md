# AAC-ELD encoder for HomeKit camera two-way audio

A small command-line encoder, `eld-enc`, built from the unmodified
[Fraunhofer FDK AAC](https://github.com/mstorsjo/fdk-aac) library. It lets
[ha-go2rtc-homekit](https://github.com/alexdonzel/ha-go2rtc-homekit) send your
voice to a HomeKit camera or video doorbell (two-way audio, "talk-back").

**You only need this for talk-back.** Live video and listening to the camera
work without it.

## Read this first: what this is for, and your responsibilities

> [!IMPORTANT]
> **Narrow purpose.** This package exists for one use only: encoding the
> short-range, real-time speech that you send from your own Home Assistant to
> a HomeKit camera or video doorbell **that you own**, on your own home
> network, for non-commercial personal use. HomeKit cameras require their
> talk-back audio in AAC-ELD, and no openly licensed AAC-ELD encoder exists, so
> this is the only way to talk through one without an Apple device.
>
> It is not a general-purpose AAC encoder and must not be used as one.

> [!WARNING]
> **You are responsible for complying with the FDK AAC licence.**
>
> - The FDK AAC library is distributed under the *Software License for The
>   Fraunhofer FDK AAC Codec Library for Android*, reproduced in full in
>   [NOTICE-FDK-AAC](NOTICE-FDK-AAC). Read it before installing.
> - **That licence grants no patent rights.** AAC, and in particular AAC-ELD,
>   may still be covered by patents. The licence says you may use the library "only for
>   purposes that are authorized by appropriate patent licenses", which the
>   licence says are available from Via Licensing (now Via Licensing
>   Alliance) or from the patent holders. Whether your use
>   is covered is for you to determine. Camera makers typically license AAC for
>   their devices, but that licence covers their product, not this software.
> - Nobody behind this repository is a party to any patent licence, gives any
>   warranty or advice on whether your use is covered, or accepts any
>   liability for your use. If in doubt, do not install it.
> - Do not redistribute the binaries from this repository, and do not use them
>   in any commercial product or service.
>
> By installing it you confirm that you have read the FDK AAC licence and that
> your use complies with it.

This repository is deliberately separate from the other HomeKit camera
repositories, so that nothing else depends on it. If it ever has to be taken
down, the rest keeps working and only talk-back stops.

## Install

From the Marketplace (Settings > Marketplace > ⋮ > Custom repositories), add
`https://github.com/alexdonzel/ha-fdk-aac-eld` as an integration and install
it. You do **not** need to add it under Settings > Devices & services: it only
places the encoder where ha-go2rtc-homekit looks for it.

Or install it by hand: download `fdk_aac_eld.zip` from the
[latest release](https://github.com/alexdonzel/ha-fdk-aac-eld/releases/latest)
and extract it to `/config/custom_components/fdk_aac_eld/`.

Supported: Home Assistant on 64-bit x86 (`x86_64`) and 64-bit ARM (`aarch64`).
The binaries are statically linked, so they don't depend on the host system's
libraries.

To remove it, uninstall it in the Marketplace or delete
`custom_components/fdk_aac_eld`.

## What is in a release

Each release is built by the GitHub Action in this repository from a pinned,
unmodified upstream FDK AAC release. Each release contains:

- `fdk_aac_eld.zip`: the encoder for each architecture, this README, the
  FDK AAC licence text and the Home Assistant manifest.
- `fdk-aac-<version>-source.tar.gz`: the complete source of the FDK AAC
  library that the binaries were built from, as the FDK AAC licence requires.
- `eld-enc-source.tar.gz`: the source of `eld-enc` and the build scripts.
- `SHA256SUMS`: checksums for the above.

Every build runs `eld-enc --selftest` on each architecture. The selftest
encodes a test tone and decodes it again with the same library. A release is
published only if every selftest passes. The Action checks for new upstream
releases weekly.

## How ha-go2rtc-homekit uses it

`eld-enc` reads 16-bit PCM on stdin and writes AAC-ELD on stdout. With
`--loas` it writes a LOAS stream (the standard self-synchronising AAC stream
format that, unlike ADTS, can carry AAC-ELD), with the stream configuration in
every frame. go2rtc reads it through its exec transcoder:

```yaml
exec:eld-enc -r 16000 -f 480 --loas#backchannel=1#audio=pcml/16000#play=<stream>
```

Without `--loas` it writes raw frames, each prefixed with its 2-byte big-endian
length (the format earlier test builds used). `eld-enc --asc` prints the codec
configuration. Run `eld-enc` with no valid arguments for its options.

## Licences

- `eld-enc` (`src/`), the Home Assistant packaging and the build scripts:
  Apache License 2.0, see [LICENSE.md](LICENSE.md).
- The FDK AAC library linked into the binaries: see
  [NOTICE-FDK-AAC](NOTICE-FDK-AAC). It is unmodified.

This project is not affiliated with or endorsed by Fraunhofer IIS, Apple or
the Home Assistant project.
