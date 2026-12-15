# Problems in other projects

This document records problems that we found in the libraries that twinlead uses. Each entry has the symptom, the cause, the steps to reproduce it, and a possible fix. An entry can become an issue or a pull request for the project later.

## mpv: CoreAudio without Cocoa calls missing functions

Status: found on 2026-12-14. Not reported. No upstream issue was found.

### Symptom

On macOS, libmpv stops with `SIGSEGV` at address 0 when the audio output starts and the log level is `v` (verbose) or higher. The stack in the crash report:

```
(address 0)
libmpv.2.dylib  ca_get_str
libmpv.2.dylib  ca_select_device
libmpv.2.dylib  init
libmpv.2.dylib  ao_init
```

With the default log level, playback works.

### Cause

`osdep/utils-mac.c` defines `cfstr_get_cstr()` and `cfstr_from_cstr()`. `meson.build` compiles this file only when the `cocoa` feature is enabled. The CoreAudio output (`audio/out/ao_coreaudio_properties.c` and `ao_coreaudio_utils.c`) also calls these functions, but `coreaudio` can be enabled without `cocoa`.

In such a build, the two symbols are not defined in `libmpv.2.dylib`:

```
$ nm -u libmpv.2.dylib | grep cfstr
_cfstr_from_cstr
_cfstr_get_cstr
```

A call to one of them goes to address 0:

- `ca_select_device()` calls `ca_get_str()` to log the name of the device. It does this only at the verbose level. `ca_get_str()` calls `cfstr_get_cstr()`.
- `ca_select_device()` calls `cfstr_from_cstr()` when the user sets `audio-device`. We did not test this path.

The code on the `master` branch on 2026-12-14 is the same.

### Our build

`scripts/build-desktop-deps.sh` builds libmpv for macOS with `-Dcoreaudio=enabled -Dcocoa=disabled`. Homebrew mpv 0.42.0 enables `cocoa` and does not have the problem.

### Steps to reproduce

1. Build libmpv 0.42.0 on macOS with `-Dlibmpv=true -Dcoreaudio=enabled -Dcocoa=disabled`.
2. Make sure that `nm -u libmpv.2.dylib` lists `_cfstr_get_cstr`.
3. In a libmpv client, set `msg-level` to `all=v` (or request log messages at the `v` level), and play a file with audio.
4. The process stops with `SIGSEGV` when the audio output opens.

In twinlead: set `"mpv_log_level": "debug"` in `config.json` and play any stream with audio.

### Possible fix

In `meson.build`, compile `osdep/utils-mac.c` for all Darwin builds, or when `coreaudio`, `audiounit` or `avfoundation` is enabled. It needs only CoreFoundation. Do not compile it only for `cocoa`.

Before a report or a patch, build libmpv with this change and make sure that the crash does not occur and that `nm -u` does not list the symbols.

### Effect on twinlead

Low. Only the macOS test build uses this libmpv, and the crash occurs only with verbose mpv logs. The Switch and Linux builds do not use CoreAudio.
