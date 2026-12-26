# Changelog

## Unreleased
**Safety**
- Originals are never overwritten when the destination contains the library or a link that leads there. Before, this was only checked with *Remove files that are no longer in the playlists* on, and links inside the destination weren't checked at all.
- A destination that contains the source files is now also recognized through a network share (`\\server\share` and `C:\...` for the same folder).
- Changing the file name pattern while some source files are missing no longer removes their copies. If the sync record comes from an older version, old copies are kept until no source file is missing.
- *Only files copied by Playlist Sync* no longer removes files that were on the destination before. Files that an older version already recorded still count as copied.
- *Never replace* could be saved as *Replace only if tags differ*, and could stay active after choosing another mode, because the three choices weren't exclusive. Please check this setting once.
- Nothing is removed while a selected playlist is empty. A deleted playlist is no longer silently replaced by another one with the same name.
- A cover that can't be read at the moment is no longer removed from the destination.
- When the destination stops answering, the sync stops and keeps the record of what was copied. An unreachable network or USB drive no longer looks like an empty one.
- Copies are written to the disk before they replace the old file.
- A source file that grows during a sync to a phone is reported instead of being cut short.
- *Sync now* in a preview is refused when the settings have changed since.
- `E:` as destination now means the whole drive, and relative paths are refused.

**Fixes**
- Files skipped by *Never replace* are properly compared after switching to another mode.
- Tracks whose tags foobar2000 hasn't loaded are reported instead of being copied to `Unknown Artist`.
- File names longer than 245 characters can be copied.
- A playlist entry whose file is gone no longer blocks another file with the same destination name.
- An album stored as one file with an embedded cue sheet appears once in `.m3u8` files instead of once per track.

## 0.2.0
**Safety**
- The check that refuses a destination containing source files now also recognizes the folder through another path, such as a junction or a mapped drive. Before, *Remove files that are no longer in the playlists* could delete the originals.
- Nothing is removed when all source files are missing. Before, changing the file name pattern while the source drive was unplugged removed every copy.
- Nothing is removed while a selected playlist no longer exists.
- When a phone stops answering, the sync stops with an error. Before, its folders could look empty and the sync record could be lost.
- Files a phone refuses to delete are reported as errors, not as removed.

**Fixes**
- Folders and files starting with `#` (for example the artist `#1 Dads`) are now remembered in the sync record, and players no longer skip them in `.m3u8` files.
- With *Only files copied by Playlist Sync* off, copies left in the old folder after changing the fixed folder in the file name pattern are now removed.
- The free space check counts the room a replaced file needs while the old one is still there.
- Cover files are read only in *Replace only if tags differ* mode, which speeds up the other modes. After switching to that mode, covers are compared by size and date once.
- *Save as* for album art accepts a name with `.jpg`, `.jpeg` or `.png` instead of adding the extension twice.
- Cancelling while album art is being looked up no longer gives a report dated 1601.

## 0.1.2
**Safety**
- With *Remove files that are no longer in the playlists* on, a destination folder that contains source files is now refused in both removal modes, not only with *Only files copied by Playlist Sync* off.
- Album covers on the destination are no longer removed when the source drive is unplugged.
- A playlist that was deleted and created again under the same name now shows as ticked in the preferences, as the sync already treated it. Before, the next *Apply* silently dropped it.

**Fixes**
- The pattern `$if2(%album artist%,Unknown Artist)\$if2(%album%,Unknown Album)\%filename%` is no longer silently replaced by the default pattern.
- Folder and file names that start with a dot (for example the artist `.38 Special`) now start with `_`. Android hides dot folders, and *remove everything* never cleaned them up. Files already copied under such a name are copied once more under the new name.
- Changing *Ignore tags* no longer copies files again in *Replace only if tags differ* mode. On the next sync the tags are read from the destination once (MTP: files are compared by size once).
- Two selected playlists that would write the same `.m3u8` file name are reported as an error instead of one overwriting the other.
- A library on a FAT32 drive is no longer copied again after a daylight-saving change.
- Album art is found for source folders with paths longer than 260 characters.

## 0.1.1
**Safety**
- With *Remove files that are no longer in the playlists* on and *Only files copied by Playlist Sync* off, a destination folder that contains source files (for example the library's own drive or folder) is now refused instead of having those files deleted.
- If the sync record (`.playlist_sync`) on the destination can't be read or comes from a newer version, the sync stops without changing anything instead of overwriting it.

**Fixes**
- Removing only files copied by Playlist Sync now also removes `.m3u8` files of playlists that were renamed or deselected, or all of them when playlist writing is turned off.
- A track that lost a name collision is no longer listed in the `.m3u8` with the path of the other file.
- Quoted text at the start of the file name pattern (e.g. `'My Music'\%artist%\...`) now keeps *remove everything* limited to that folder.
- The build script finds Visual Studio Build Tools, not only full Visual Studio.

## 0.1.0
First release. A modern x64/x86 replacement for the abandoned foo_ows (One Way Sync).

**Sync**
- One-way sync of selected foobar2000 playlists to a folder, USB drive, memory card, network share or MTP device (phones and players without a drive letter, `mtp://Device/Storage/Folder`; **Browse** lists connected devices).
- File name pattern using title formatting. Default: `Album Artist\Album (Date)\NN - Title.ext`, with the disc number for multi-disc albums and "Unknown Artist"/"Unknown Album" fallbacks. The pattern may include the extension itself (e.g. `.$ext(%_path%)`).
- Choice of when existing files are replaced: size or date differs, tags differ (ReplayGain ignored, extra tags can be ignored, optionally also re-encodes), or never.
- Optional removal of files that are no longer in the playlists: only files copied by Playlist Sync (default), or everything inside the synced folder. Hidden files and folders (such as Android's `.thumbnails`) are never removed.
- A hidden sync record (`.playlist_sync`) on each destination makes comparisons fast and works with phones that don't keep file dates.

**Extras**
- Copy album art into each album folder: image files next to the tracks (`folder`, `front`, `cover` by default) or the embedded front cover, saved as `folder.jpg`/`.png` (name configurable).
- `.m3u8` playlist files with relative paths (Windows or Linux style).
- Optional `.nomedia` file in the destination folder.
- Optional preservation of created/modified dates.

**Reports and safety**
- Preview mode, and a report window after every run listing each file added, replaced, removed or skipped with the reason; filter, sort, double-click to show in Explorer, export to TXT/CSV.
- Optional log of each sync in the foobar2000 profile (on by default).
- Free-space check before anything changes, safe copies (temporary file, then rename) and a safety check against accidental mass deletion.
