#pragma once

#include <sqlite3.h>

namespace aurora::sqlite {

// Opens, creating it if needed, an on-disk cache database (dawn_cache.db, pipeline_cache.db). Elsewhere
// this is sqlite3_open. On the Nintendo Switch it goes through SQLite's unix VFS without locking, with
// "sdmc:/" paths taken as absolute and libnx's file semantics made POSIX (sqlite_open.cpp).
int open_cache_db(const char* path, sqlite3** db);

// The pragmas a cache database runs with after it is opened. Elsewhere WAL with NORMAL syncs. The Switch's
// SQLite has no WAL, so there the rollback journal is kept between transactions (PERSIST: no file made and
// deleted for each one) and nothing waits for the SD card to sync: a cache that a power cut leaves unusable is
// set aside and made again, and its contents can always be rebuilt.
const char* cache_db_pragmas();

// Moves a cache database that could not be used out of the way, as <path>.bad (replacing an older one),
// so that a new one is made in its place. The caches can always be rebuilt.
void set_aside_cache_db(const char* path);

} // namespace aurora::sqlite
