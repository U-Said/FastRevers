/* FastRevers for Linux: the protocol between the system service (fastreversd, root) and the session helper
 * (fastrevers, runs as the user). Text lines over a Unix socket.
 *
 * The service sees keys (evdev) and types (uinput); the helper knows the layouts of the desktop and switches them.
 * What the service sends to the helper: layout questions, switch requests and a word to remember after the user
 * undid its fix (the same word the other versions write to exceptions.txt). Keystrokes are never sent, except the
 * code of a held key that came from the helper itself (F).
 *
 * service -> helper
 *   Q                      which layout is active? -> "C <index> <app_excluded 0|1>"
 *   S <index>              switch to this layout    -> "OK" when done, or "P <mods> <key> <count>": the service
 *                                                     presses the desktop's switch shortcut itself (mods: evdev
 *                                                     codes joined by '+', or '-')
 *   L <word>               the user undid the fix of this word: add it to the exceptions
 *   F <key>                let go of this key (evdev code), still held by a remote desktop program
 *   R                      send the layouts, options and exceptions again (Y, T, E, W...): sent when this user's
 *                          helper becomes the one in use; lines of other helpers are ignored
 * helper -> service (any time)
 *   Y <lang>:<layout>:<variant> ...   the desktop's layouts in order (lang: en ru uk he xx; variant '-' if none)
 *   T <auto 0|1> <double_shift 0|1> [<backspace_undo 0|1> <two_capitals 0|1>]   options
 *   E                                 clear the exceptions; then
 *   W <line>                          one line of exceptions.txt (words, @app, # comments)
 *   K <key> <value>                   a key or click from a remote desktop program on X11 (evdev code; 1 down, 0 up)
 *   U                                 install the update (the service checks and installs it itself)
 */
#ifndef FR_PROTO_H
#define FR_PROTO_H

#define FR_SOCKET "/run/fastrevers.sock"
#define FR_VIRTUAL_NAME "FastRevers virtual keyboard"
#define FR_MAX_LAYOUTS 8

#endif
