# UWS6152 AIDL audio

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
