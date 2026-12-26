# How to arrange your music in folders

The main rule: **one folder with songs is one record**. In the settings (the lock at the bottom right, or F2) choose the main folder that holds the folders of your albums.

```
Music/                               ← choose this folder in the settings
├── Queen/
│   ├── 1975 - A Night at the Opera/
│   │   ├── 01 - Death on Two Legs.flac
│   │   ├── 02 - Lazing on a Sunday Afternoon.flac
│   │   └── cover.jpg
│   └── 1977 - News of the World/
│       └── …
├── Pink Floyd - 1973 - The Dark Side of the Moon/
│   └── …
└── Chubby Checker - The Twist.mp3   ← a single file becomes a 45
```

Folders can be nested as deep as you like, for example `Rock/British/Queen/1975 - A Night at the Opera`.

## Where the names come from

First the jukebox looks at the tags inside the files: album, artist, album artist, year, track number. If the tags are filled in, folders and files can have any names.

Without tags the names help. Any of these will do:

| Folder of the album | What the record says |
| --- | --- |
| `Queen/1975 - A Night at the Opera` | Queen, "A Night at the Opera", 1975 |
| `Queen - 1975 - A Night at the Opera` | the same |
| `Queen - A Night at the Opera (1975) [FLAC]` | the same, the note in square brackets is not shown |

Songs follow the track numbers in the tags. If there are none, or they repeat, songs follow the names of the files. So start the names with a number: `01 - Death on Two Legs.flac`. The number itself is not written on the record.

## Cover

Put a picture into the folder of the album and name it `cover`, `front` or `folder` (JPG, PNG, WebP, BMP, GIF). If it is the only picture there, its name hardly ever matters. A folder inside named `Covers`, `Scans` or `Artwork` works too. If there is no picture, the cover comes from the music file, and if that has none either, the jukebox draws a sleeve of its own.

## Special cases

- **An album on several discs.** Make `CD1`, `CD2` (or `Disc 1`, `Disc 2`) inside the folder of the album. Each disc becomes a record of its own: "Live · 1", "Live · 2". Put the shared cover next to them, in the folder of the album. If there are no tags, name the folder of the album with the artist: `Queen - Live`.
- **A compilation.** Put all the songs into one folder. If the tags name different artists, the record says "Various artists", and its title is the album from the tags or the name of the folder.
- **One big file and a CUE sheet.** Put the `.cue` next to the file, and the record is split into songs.
- **Many albums mixed in one folder.** They become separate records if every song has an album in its tags and every album has at least three songs. Separate folders are still the safer way.
- **Files right in the chosen folder.** Songs with the same album in their tags come together as one record, the others become singles.

Records stand on the shelf in alphabetical order of artists (The and A at the beginning do not count), and by year within one artist.

## If something looks wrong

- **A new record has not appeared.** Usually it appears by itself a few seconds after you copy it. On network drives this takes up to 15 minutes. If you do not want to wait, press `F5` or "Refresh shelf" in the settings.
- **Several records instead of one album**, or the other way round. Check that the songs are in one folder and that their tags spell the album the same way.
- **A wrong name or year.** Correct the tags, for example in [MusicBrainz Picard](https://picard.musicbrainz.org) or [Mp3tag](https://www.mp3tag.de/en/). Tags count for more than the names of folders.
- **A file is not on the shelf.** Files with copy protection (DRM) do not play. Folders and files whose names start with a dot count as hidden, except names like `...And Justice for All`.
