#pragma once

// The librarian is this same program started with "--librarian". It walks the media folder,
// reads tags and prepares covers. A broken file can at worst take this process down;
// LibrarianClient restarts it and skips the file.
int runLibrarian();
