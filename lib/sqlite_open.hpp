#pragma once

#include <sqlite3.h>

namespace aurora::sqlite {

// Opens, creating it if needed, an on-disk cache database (dawn_cache.db, pipeline_cache.db). Elsewhere
// this is sqlite3_open. On the Nintendo Switch it goes through SQLite's unix VFS without locking, with
// "sdmc:/" paths taken as absolute and libnx's file semantics made POSIX (sqlite_open.cpp).
int open_cache_db(const char* path, sqlite3** db);

// Moves a cache database that could not be used out of the way, as <path>.bad (replacing an older one),
// so that a new one is made in its place. The caches can always be rebuilt.
void set_aside_cache_db(const char* path);

} // namespace aurora::sqlite
