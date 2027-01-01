# UWS6152 AIDL audio

## Android 12 test path

Android 12 supports AIDL IPC, but its stock audio framework uses HIDL audio.
`legacy-primary.c` implements the standard `audio_hw_device` primary module
for the existing AOSP HIDL adapter, using tinyalsa and ALSA PCM C0D0 directly.
Use `audio-android12.mk` instead of `audio.mk` for this product. Do not include
both product fragments. High-version systems use the native AIDL service.

The standalone remote `audio-hal.yml` workflow builds ARM and ARM64 primary
modules using frozen AOSP VNDK30 headers, the runner's Android NDK, and tinyalsa.
It does not require a full AOSP checkout. The native AIDL service still needs
the matching AOSP source/build environment and is not built by that workflow.
No HAL is installed merely by compiling it. Real PCM endpoints and codec/DSP
routes must exist before playback/capture can work; errors are propagated.
On the existing working branch, dispatch the already registered
`kernel-arm64.yml` workflow with `target=audio`. GitHub returns 404 when trying
to dispatch the new `audio-hal.yml` before it exists on the default branch.
This does not require creating or changing another branch.

Blob audit: `/vendor/lib/hw/audio.primary.ums312.so` has 18 direct DT_NEEDED
dependencies. The shipping `audio_pcm.xml` references 17 distinct device IDs;
`audio_route.xml` references 109 distinct control names. The blob also accesses
private DSP dump/voice nodes and `/sys/devices/platform/audiocp_boot` control.
For a verbatim legacy kernel port the blob is a useful comparison, but for the
standard ALSA path a small primary backend avoids restoring that entire ABI.

## Native AIDL target

Target: Android 16 AOSP `hardware/interfaces` commit
`5688f7eb1e117ed26e642a695de300b7683acb87`, audio.core V3. Android 17/18
must be compiled and tested against their own platform interfaces and VTS.

This directory belongs in an AOSP device/vendor source tree. Include `audio.mk`
in the device product and add `sepolicy` to `BOARD_VENDOR_SEPOLICY_DIRS`.
Build with `m android.hardware.audio.service-aidl.uws6152` in that tree.
Remove the legacy core HIDL audio service and corresponding manifest entries
in the product being built; do not start two primary audio services.

The primary module uses the AOSP AIDL core and its tinyalsa stream backend
directly. No vendor HIDL bridge is added. Playback/capture target ALSA card 0,
PCM 0. The kernel machine driver must supply the real VBC/SC2730 routes and
control the codec/DSP power sequence when a PCM stream is opened or closed.
The primary stream does not use the reference emulator's simulated stream or
periodic transfer skipping. Remote submix uses AOSP's module implementation.

Current policy is an initial 48 kHz S16 stereo playback / mono microphone
profile, pending real ALSA capability checks. Offload, Bluetooth, USB audio,
hardware volume, microphone calibration, effects and telephony are not yet
integrated or tested. Policy profiles must be updated from actual PCM results.

This service has not been compiled in a complete AOSP tree or installed. The
Android 12 GSI remains the kernel test environment; its framework does not
serve as the AIDL HAL integration test. No system/product partition is changed.

The current kernel has no registered sound card. Required hardware chain from
4.14.98: AUDCP firmware boot and access, mailbox/audio SIPC command transport,
VBC v4 DAI, DMA PCM, SC2730 digital/analog codec, and the board machine route.
Core ALSA config alone does not complete this chain.

`uws6152-alsa-probe` enumerates the actual `/dev/snd` PCM endpoints and queries
`PCM_INFO` / `HW_REFINE` using the standard ALSA UAPI. It does not start PCM
streaming. The static ARM64 version compiles and executes on the current GSI;
it currently reports `/dev/snd: No such file or directory`, as expected before
the hardware chain is registered. Use it again after the machine driver probes.
