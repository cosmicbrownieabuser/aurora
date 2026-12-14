#include "sqlite_open.hpp"

#include <cstdio>
#include <string>

#ifdef __SWITCH__
// SQLite on the Nintendo Switch, from Alek's Ultimate NX Edition of Dusklight (lib/sqlite_switch_paths.cpp and
// lib/sqlite_cache_open.cpp of its Aurora, CC0). What SQLite's unix VFS assumes and libnx does differently:
//
//   locking             fcntl(F_SETLK)                 libnx has none: the "unix-none" VFS, which does not lock
//   absolute paths      start with '/'                 every path here starts with a mount, "sdmc:/..."
//   read past the end   a short read                   -1 with EIO, which SQLite reports as a malformed file
//   write past the end  the gap reads as zeros         the gap holds whatever was there
//   stat() of a file    works                          EIO while this process has it open for writing
//   this process has open
//
// So the VFS used here is unix-none with its full-path method replaced, and the reads, writes and stat() in
// SQLite's own system call table are wrapped to behave as POSIX says. Everything else is SQLite's own code.
#include "internal.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <mutex>

#include <sys/stat.h>
#include <unistd.h>

namespace aurora::sqlite {
namespace {

constexpr Module Log{"aurora::sqlite"};
constexpr const char* kVfsName = "switch-paths";

sqlite3_vfs* g_base = nullptr;
sqlite3_vfs g_vfs{};
std::once_flag g_registerOnce;
bool g_registered = false;

// "<mount>:/...": a mount name, a colon, then a slash
bool is_mount_qualified(const char* path) {
  if (path == nullptr) {
    return false;
  }
  const char* colon = std::strchr(path, ':');
  if (colon == nullptr || colon == path || colon[1] != '/') {
    return false;
  }
  for (const char* c = path; c < colon; ++c) {
    const bool ok = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '-' ||
                    *c == '_';
    if (!ok) {
      return false;
    }
  }
  return true;
}

// SQLite takes a path that does not start with '/' as relative and puts the working directory in front
int full_pathname(sqlite3_vfs* vfs, const char* path, int outLength, char* out) {
  if (!is_mount_qualified(path)) {
    return g_base->xFullPathname(vfs, path, outLength, out);
  }
  const size_t length = std::strlen(path);
  if (outLength <= 0 || length + 1 > static_cast<size_t>(outLength)) {
    return SQLITE_CANTOPEN;
  }
  std::memcpy(out, path, length + 1);
  return SQLITE_OK;
}

using ReadFn = ssize_t (*)(int, void*, size_t);
using WriteFn = ssize_t (*)(int, const void*, size_t);
using PreadFn = ssize_t (*)(int, void*, size_t, off_t);
using PwriteFn = ssize_t (*)(int, const void*, size_t, off_t);
using StatFn = int (*)(const char*, struct stat*);
using FstatFn = int (*)(int, struct stat*);

sqlite3_syscall_ptr g_realRead = nullptr;
sqlite3_syscall_ptr g_realWrite = nullptr;
sqlite3_syscall_ptr g_realPread = nullptr;
sqlite3_syscall_ptr g_realPwrite = nullptr;
sqlite3_syscall_ptr g_realStat = nullptr;
sqlite3_syscall_ptr g_realFstat = nullptr;
bool g_statNoted = false;

// The size from lseek(SEEK_END), one request to the file system, where libnx's fstat() makes four (the size, and
// each of three timestamps converted by the time service). The position is put back where it was.
off_t file_size(int fd) {
  const off_t position = ::lseek(fd, 0, SEEK_CUR);
  if (position < 0) {
    struct stat st{};
    return reinterpret_cast<FstatFn>(g_realFstat)(fd, &st) == 0 ? st.st_size : -1;
  }
  const off_t size = ::lseek(fd, 0, SEEK_END);
  ::lseek(fd, position, SEEK_SET);
  return size;
}

// Zeros from `from` up to `to`, written with `writeAt`
template <typename WriteAt>
bool fill_zeros(off_t from, off_t to, WriteAt writeAt) {
  static const char zeros[4096] = {};
  while (from < to) {
    const size_t n = static_cast<size_t>(std::min<off_t>(to - from, static_cast<off_t>(sizeof(zeros))));
    const ssize_t written = writeAt(zeros, n, from);
    if (written <= 0) {
      return false;
    }
    from += written;
  }
  return true;
}

ssize_t shim_pread(int fd, void* buffer, size_t n, off_t offset) {
  const off_t size = file_size(fd);
  if (size >= 0) {
    if (offset >= size) {
      return 0;
    }
    if (static_cast<off_t>(offset + n) > size) {
      n = static_cast<size_t>(size - offset);
    }
  }
  return reinterpret_cast<PreadFn>(g_realPread)(fd, buffer, n, offset);
}

ssize_t shim_pwrite(int fd, const void* buffer, size_t n, off_t offset) {
  const off_t size = file_size(fd);
  if (size >= 0 && offset > size) {
    fill_zeros(size, offset, [fd](const void* b, size_t length, off_t at) {
      return reinterpret_cast<PwriteFn>(g_realPwrite)(fd, b, length, at);
    });
  }
  return reinterpret_cast<PwriteFn>(g_realPwrite)(fd, buffer, n, offset);
}

// Without pread and pwrite, SQLite seeks and then reads or writes
ssize_t shim_read(int fd, void* buffer, size_t n) {
  const off_t offset = ::lseek(fd, 0, SEEK_CUR);
  const off_t size = file_size(fd);
  if (offset >= 0 && size >= 0) {
    if (offset >= size) {
      return 0;
    }
    if (static_cast<off_t>(offset + n) > size) {
      n = static_cast<size_t>(size - offset);
    }
  }
  return reinterpret_cast<ReadFn>(g_realRead)(fd, buffer, n);
}

ssize_t shim_write(int fd, const void* buffer, size_t n) {
  const off_t offset = ::lseek(fd, 0, SEEK_CUR);
  const off_t size = file_size(fd);
  if (offset >= 0 && size >= 0 && offset > size) {
    fill_zeros(size, offset, [fd](const void* b, size_t length, off_t at) {
      if (::lseek(fd, at, SEEK_SET) != at) {
        return static_cast<ssize_t>(-1);
      }
      return reinterpret_cast<WriteFn>(g_realWrite)(fd, b, length);
    });
    ::lseek(fd, offset, SEEK_SET);
  }
  return reinterpret_cast<WriteFn>(g_realWrite)(fd, buffer, n);
}

// SQLite asks stat() for the mode to give a new -journal file, while the database is open. A file that exists
// but cannot be looked at right now is reported as a plain 0644 file.
int shim_stat(const char* path, struct stat* out) {
  const int result = reinterpret_cast<StatFn>(g_realStat)(path, out);
  if (result == 0 || errno == ENOENT || errno == ENOTDIR || errno == ENAMETOOLONG) {
    return result;
  }
  const int error = errno;
  std::memset(out, 0, sizeof(*out));
  out->st_mode = S_IFREG | 0644;
  out->st_nlink = 1;
  if (!g_statNoted) {
    g_statNoted = true;
    Log.info("stat() refused on an open file (errno {}, '{}'); treating it as a plain file", error, path);
  }
  return 0;
}

void swap_in(sqlite3_vfs* vfs, const char* name, sqlite3_syscall_ptr& real, sqlite3_syscall_ptr shim) {
  if (real != nullptr) {
    return;
  }
  real = vfs->xGetSystemCall(vfs, name);
  if (real != nullptr) {
    vfs->xSetSystemCall(vfs, name, shim);
  }
}

void register_switch_vfs() {
  g_base = sqlite3_vfs_find("unix-none");
  if (g_base == nullptr || g_base->iVersion < 3 || g_base->xSetSystemCall == nullptr) {
    Log.error("SQLite has no usable unix-none VFS; the caches stay off");
    return;
  }
  g_realFstat = g_base->xGetSystemCall(g_base, "fstat");
  g_realStat = g_base->xGetSystemCall(g_base, "stat");
  if (g_realFstat == nullptr || g_realStat == nullptr) {
    Log.error("SQLite has no fstat or stat to wrap; the caches stay off");
    return;
  }
  // The system call table is shared by all of SQLite's unix VFSes, so these apply to unix-none too
  swap_in(g_base, "read", g_realRead, reinterpret_cast<sqlite3_syscall_ptr>(shim_read));
  swap_in(g_base, "write", g_realWrite, reinterpret_cast<sqlite3_syscall_ptr>(shim_write));
  swap_in(g_base, "pread", g_realPread, reinterpret_cast<sqlite3_syscall_ptr>(shim_pread));
  swap_in(g_base, "pwrite", g_realPwrite, reinterpret_cast<sqlite3_syscall_ptr>(shim_pwrite));
  g_base->xSetSystemCall(g_base, "stat", reinterpret_cast<sqlite3_syscall_ptr>(shim_stat));

  // A copy of the whole VFS with one method replaced. pAppData stays as it is: SQLite's unix VFS keeps its
  // own data there (putting anything else in it crashed Alek's build on its first open).
  g_vfs = *g_base;
  g_vfs.zName = kVfsName;
  g_vfs.xFullPathname = full_pathname;
  const int result = sqlite3_vfs_register(&g_vfs, 0);
  if (result != SQLITE_OK) {
    Log.error("Could not register the {} VFS: {}", kVfsName, result);
    return;
  }
  g_registered = true;
}

} // namespace

int open_cache_db(const char* path, sqlite3** db) {
  std::call_once(g_registerOnce, register_switch_vfs);
  if (!g_registered) {
    *db = nullptr;
    return SQLITE_CANTOPEN;
  }
  return sqlite3_open_v2(path, db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, kVfsName);
}

} // namespace aurora::sqlite

#else

namespace aurora::sqlite {

int open_cache_db(const char* path, sqlite3** db) { return sqlite3_open(path, db); }

} // namespace aurora::sqlite

#endif

namespace aurora::sqlite {

const char* cache_db_pragmas() {
#ifdef __SWITCH__
  return "PRAGMA journal_mode=PERSIST; PRAGMA journal_size_limit=4194304; PRAGMA synchronous=OFF;";
#else
  return "PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL;";
#endif
}

void set_aside_cache_db(const char* path) {
  const std::string original{path};
  const std::string aside = original + ".bad";
  std::remove(aside.c_str());
  std::rename(original.c_str(), aside.c_str());
  std::remove((original + "-journal").c_str());
}

} // namespace aurora::sqlite
