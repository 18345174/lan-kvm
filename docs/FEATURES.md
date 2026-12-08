# Feature Specification

## Control transfer

The controller owns the local pointer until it reaches the right edge of its primary display. The edge margin and hysteresis are configurable in `EdgeConfig`. The first outward movement enters remote mode. Subsequent local mouse and keyboard events are consumed locally and sent to the target.

The target starts in remote mode. Its local pointer and keyboard events are consumed while remote mode is active. When the real target pointer reaches the left edge and continues moving left, it sends `cursor_leave`, releases remote state, and returns to local input. The controller receives that message and warps its pointer to the right edge of its primary display.

Keyboard input is normalized across platforms: Mac Command is injected as Windows Ctrl, and Windows Ctrl is injected as Mac Command. The ANSI number row, punctuation, function keys, navigation keys, and numeric keypad use platform-specific key-code mappings rather than forwarding one platform's numeric code as the other platform's virtual key.

Injected events are tagged at the native hook layer. Windows uses injected mouse events for target-side edge detection while preventing injected keyboard events from becoming local key state. Input frames leave the hook callback through a bounded asynchronous socket queue so a slow LAN peer cannot freeze the system input hook. A disconnect or stop calls `release_all()` on the active platform adapter. `Ctrl+Alt+Esc` on Windows, or `Command+Option+Esc` on macOS, is an emergency return-to-local shortcut.

## Clipboard contract

Every clipboard item is announced with type, byte count, transfer ID, name, and a loop-detection digest. Payloads are sent in ordered chunks up to 512 KiB. The receiver accepts a transfer only when its size and digest match the offer.

Supported kinds:

- UTF-8 text.
- HTML bytes.
- RTF bytes.
- PNG or native bitmap bytes where the platform adapter exposes them.
- Newline separated file paths mapped to macOS file URLs or Windows `CF_HDROP`.

The protocol caps a clipboard item at 32 MiB. Large files should use a shared directory; clipboard file lists transfer paths and do not copy file contents.

## Session and security

The agent uses a TCP session after LAN discovery. The hello message includes the device identity and screen geometry. The proof is HMAC-SHA256 over the device ID and protocol label using the shared pairing secret.

The protocol has explicit release, disconnect, ping, offer, chunk, complete, cancel, and layout message types. Unknown message types are ignored for forward compatibility. Frames have a magic value, version, type, and bounded length.

## Current platform boundary

The macOS adapter is compiled and tested on the development Mac. The Windows adapter is implemented against Win32 APIs but requires a Windows SDK build and runtime test on a Windows machine. The current repository does not include a graphical settings window or an installer; command-line options are the configuration surface for this first complete agent.
