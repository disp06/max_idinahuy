# 0.2.4 validation

The 0.2.4 VPK was cross-compiled with VitaSDK and checked for archive integrity and version metadata. Host simulations covered welcome choices, saved preferences, existing voice detection, Settings, retry requests, focus view and timed page turns. The audio harness covers normal output, thread creation failure and thread startup failure using synthetic samples. These tests do not exercise physical Vita hardware. Historical notes below refer to earlier builds.

# Validation status — 0.1.0

## Passed

- Cross-compilation and VPK creation with VitaSDK 2026.08 / GCC 15.2.0.
- VPK contains executable, application metadata, LiveArea assets and Cyrillic font.
- Supplied speech libraries are ELF32 ARM; their relocation types are supported
  by the included loader.
- In the host ARM emulator: static constructors, engine creation, the original
  APK certificate API, Maxim voice loading, UTF-16LE selection, and speech-stream
  creation completed successfully.

## Not established

- The first PCM synthesis call did not complete within the host probe's
  300-million-instruction limit. No successful audio output is claimed.
- The host probe uses its own incomplete ABI adapter. Its result is not a
  test of the Vita adapter, and does not prove a Vita hang or a Vita success.
- Installation, runtime memory use, synthesis speed, playback and reader
  controls have not been tested on physical PS Vita hardware.

This is an experimental device-test build. The next required evidence is
`ux0:data/maxim/run.log` from the first Vita run, and a crash dump if produced.

## 0.2.0 reader update

VitaSDK build and VPK archive checks passed. A host test exercised the reader
file code with a 5 MiB UTF-8 TXT, seeking off a UTF-8 continuation byte, saving
and restoring a position near 4 MiB, and opening another book with its own
position. Portrait rendering, display power, and IVONA playback still need
hardware verification.
