# ncxmms2

[![Build Status](https://travis-ci.org/pkunavin/ncxmms2.svg?branch=master)](https://travis-ci.org/pkunavin/ncxmms2)

## About
ncxmms2 is an ncurses xmms2 client. This project is inspired by
[ncmpcpp](http://ncmpcpp.rybczak.net/) and aimed to have similiar look and feel.

## Status
The project is still under development but already in pretty usable state.
Currently supported features:
 * Base features:
   * Display playback status
   * Playback control
 
  
 * Screens:
  * Help
  * Active playlist
  * Local file system browser
  * Server side browser
  * Medialib browser
  * Playlists browser
  * Equalizer
  * Visualizer (audio spectrum)
  * Now playing (artist / album / song info with album cover)

## Key bindings
Screens switching:
 * `1` - Help 
 * `2` - Active playlist
 * `3` - Local file system browser
 * `4` - Server side browser
 * `5` - Medialib browser
 * `6` - Playlists browser
 * `7` - Equalizer
 * `8` - Visualizer
 * `0` - Now playing (startup screen)
  
Playback control:
 * `P` - Toggle
 * `s` - Stop
 * `>` - Next
 * `<` - Prev
 * `f` - Seek forward
 * `b` - Seek backward

List view:
 * `up arrow` - Move cursor up
 * `down arrow` - Move cursor down
 * `Page Up` - Move cursor up by half page
 * `Page Down` - Move cursor down by half page
 * `Home` - Move cursor to the first item
 * `End` - Move cursor to the last item
 * `insert` - Toggle selection
 * `*` - Invert selection
 * `+` - Select items by regular expression
 * `\` - Unselect items by regular expression
 * `.` - Jump to next selected item
 * `,` - Jump to previous selected item
  
Playlists browser:
 * `n` - Create new playlist
 * `Delete` - Remove playlist
 * `r` - Rename playlist
 * `o` - Go to currently active playlist
  
Playlist view:
 * `c` - Clear playlist
 * `S` - Shuffle playlist
 * `o` - Go to currently playing song
 * `m` - Move selected songs
 * `Ctrl + O` - Add file / directory
 * `Ctrl + U` - Add url
 * `i` - Show song info
  
File system browser:
 * `space` - Add file or directory to active playlist
 * `enter` - Play file in active playlist
 * `left arrow` - Go up
 * `g` - Change directory
 * `R` - Reload directory
 * `i` - Show song info
 * ``` - Change tag used for left column
 
Medialib browser:
 * `R` - Refresh
 * `space` - Add artist / album / song to active playlist
 * `enter` - Play artist / album / song in active playlist
 * `i` - Show song info

Visualizer:
 * The spectrum is displayed as 16 bands per channel: the left channel is drawn
   in the left half of the screen and the right channel in the right half.
 * The spectrum is rendered from PCM data provided by the XMMS2 visualization
   subsystem. The `visualization` effect has to be enabled in the XMMS2 effect
   chain, for example (use the first free `effect.order.N` slot):
   ```
   xmms2 server config effect.order.1 visualization
   ```
   The effect is applied when a playback stream is created, so restart playback
   after enabling it. The visualizer screen also shows a hint if it receives no
   data.
 * XMMS2 visualization only supports 44.1 kHz streams. For other sample rates
   (for example 48 kHz) the spectrum is not available.
 * Peak markers above the bars rise instantly to the maximum and fall down
   gradually. Their falloff speed is set by the `peakFalloff` option in percent
   of the full scale per second (`0` disables the markers).
 * Refresh rate can be changed with the `fps` option in the `[VisualizerScreen]`
   config section.

Now playing:
 * Shows the current artist, album and song tags. Additional album information
   and the cover art are fetched from MusicBrainz and the Cover Art Archive when
   `fetchRemoteInfo` is enabled in the `[NowPlayingScreen]` config section.
   If MusicBrainz is unavailable, the iTunes Search API is used as a fallback.
 * Embedded artwork from the media file is used when available. Downloaded
   covers are cached in `~/.cache/ncxmms2/covers`.
 * If no cover is found within `coverTimeout` seconds (default `15`), the
   cover status changes to `Cover: not found`.
 * Remote info requires libsoup3.
 * Cover art rendering requires libcaca and Imlib2; without them the screen
   still shows the tags.

## Settings
For customization see ncxmms2.conf and ncxmms2.colors.
