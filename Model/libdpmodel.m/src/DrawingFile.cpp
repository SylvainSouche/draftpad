// A drawing file and the lock that keeps other instances off it.
#include <dp/DrawingFile.h>
#include <dp/Error.h>

#include <cerrno>
#include <cstring>
#include <string>

#include <fcntl.h>
#include <sys/stat.h>

#ifdef _WIN32
// The C runtime's descriptors, and a lock taken through the file's
// handle: what flock, pread and pwrite do elsewhere.
#include <io.h>
#include <windows.h>
#else
#include <sys/file.h>
#include <unistd.h>
#endif

namespace dp {

namespace {

#ifdef _WIN32
using Stat = struct _stat64;
using Offset = long long;
int fstatOf(int fd, Stat *st) { return ::_fstat64(fd, st); }
int statOf(const char *path, Stat *st) { return ::_stat64(path, st); }
int openFile(const char *path, int flags, int mode = 0)
{
    return ::_open(path, flags | _O_BINARY | _O_NOINHERIT, mode);
}
void closeFile(int fd) { ::_close(fd); }
long long readAt(int fd, char *buf, std::size_t n, Offset at)
{
    if (::_lseeki64(fd, at, SEEK_SET) < 0)
        return -1;
    return ::_read(fd, buf, unsigned(n));
}
long long writeAt(int fd, const char *buf, std::size_t n, Offset at)
{
    if (::_lseeki64(fd, at, SEEK_SET) < 0)
        return -1;
    return ::_write(fd, buf, unsigned(n));
}
int truncateFile(int fd) { return ::_chsize_s(fd, 0) == 0 ? 0 : -1; }
int syncFile(int fd) { return ::_commit(fd); }
/// An exclusive lock on one byte far past the end, so that it keeps
/// other instances from writing without keeping anyone from reading.
bool tryLock(int fd)
{
    HANDLE h = reinterpret_cast<HANDLE>(::_get_osfhandle(fd));
    OVERLAPPED o{};
    o.Offset = 0xfffffff0u;
    o.OffsetHigh = 0x7fffffffu;
    if (::LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY,
                     0, 1, 0, &o))
        return true;
    errno = ::GetLastError() == ERROR_LOCK_VIOLATION ? EWOULDBLOCK : EIO;
    return false;
}
long long mtimeOf(const Stat &st) { return st.st_mtime * 1000000000LL; }
#else
using Stat = struct stat;
using Offset = off_t;
int fstatOf(int fd, Stat *st) { return ::fstat(fd, st); }
int statOf(const char *path, Stat *st) { return ::stat(path, st); }
int openFile(const char *path, int flags, int mode = 0)
{
    return ::open(path, flags | O_CLOEXEC, mode);
}
void closeFile(int fd) { ::close(fd); }
long long readAt(int fd, char *buf, std::size_t n, Offset at)
{
    return ::pread(fd, buf, n, at);
}
long long writeAt(int fd, const char *buf, std::size_t n, Offset at)
{
    return ::pwrite(fd, buf, n, at);
}
int truncateFile(int fd) { return ::ftruncate(fd, 0); }
int syncFile(int fd) { return ::fsync(fd); }
bool tryLock(int fd) { return ::flock(fd, LOCK_EX | LOCK_NB) == 0; }
long long mtimeOf(const Stat &st)
{
#if defined(__APPLE__)
    return st.st_mtimespec.tv_sec * 1000000000LL +
           st.st_mtimespec.tv_nsec;
#else
    return st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec;
#endif
}
#endif

[[noreturn]] void ioError(const std::string &what, const std::string &path)
{
    throw Error("io-error", what + " " + path + ": " + std::strerror(errno));
}

/// Takes the instance lock of an open file.
// @impl 0f87-6b19-659a-10e1
void lockOrThrow(int fd, const std::string &path)
{
    if (tryLock(fd))
        return;
    int err = errno;
    closeFile(fd);
    if (err == EWOULDBLOCK)
        // @impl 0f87-6b19-659a-10e1
        throw Error("file-in-use",
                    path + " is in use by another instance; it can be "
                           "opened read-only",
                    {{"path", path}, {"readOnlyAvailable", true}});
    errno = err;
    ioError("cannot lock", path);
}

} // namespace

DrawingFile::DrawingFile(std::string path, int fd, bool readOnly)
    : path_(std::move(path)), fd_(fd), readOnly_(readOnly)
{
}

DrawingFile::~DrawingFile()
{
    if (fd_ >= 0)
        closeFile(fd_); // also releases the lock
}

std::unique_ptr<DrawingFile> DrawingFile::open(const std::string &path,
                                               bool readOnly)
{
    int fd = openFile(path.c_str(), readOnly ? O_RDONLY : O_RDWR);
    if (fd < 0)
        ioError("cannot open", path);
    if (!readOnly)
        lockOrThrow(fd, path);
    std::unique_ptr<DrawingFile> f(new DrawingFile(path, fd, readOnly));
    f->remember();
    return f;
}

std::unique_ptr<DrawingFile> DrawingFile::create(const std::string &path)
{
    int fd = openFile(path.c_str(), O_RDWR | O_CREAT, 0666);
    if (fd < 0)
        ioError("cannot create", path);
    lockOrThrow(fd, path);
    std::unique_ptr<DrawingFile> f(new DrawingFile(path, fd, false));
    f->remember();
    return f;
}

void DrawingFile::remember()
{
    Stat st;
    if (fstatOf(fd_, &st) != 0)
        ioError("cannot stat", path_);
    mtimeNs_ = mtimeOf(st);
    size_ = st.st_size;
}

// @impl 0f87-6b19-659a-10e1
bool DrawingFile::changedOnDisk() const
{
    Stat st;
    if (statOf(path_.c_str(), &st) != 0)
        return true; // removed or replaced
    return mtimeOf(st) != mtimeNs_ || st.st_size != size_;
}

nlohmann::json DrawingFile::read()
{
    std::string text;
    char buf[65536];
    Offset at = 0;
    for (;;) {
        long long n = readAt(fd_, buf, sizeof buf, at);
        if (n < 0)
            ioError("cannot read", path_);
        if (n == 0)
            break;
        text.append(buf, static_cast<std::size_t>(n));
        at += n;
    }
    remember();
    try {
        return nlohmann::json::parse(text);
    } catch (const nlohmann::json::exception &e) {
        throw Error("bad-file", path_ + " is not JSON: " + e.what());
    }
}

void DrawingFile::write(const nlohmann::json &content, bool force)
{
    if (readOnly_)
        throw Error("read-only", path_ + " was opened read-only");
    if (!force && changedOnDisk())
        throw Error("file-changed",
                    path_ + " changed on disk since it was opened",
                    {{"path", path_}});
    std::string text = content.dump(2) + "\n";
    if (truncateFile(fd_) != 0)
        ioError("cannot truncate", path_);
    std::size_t done = 0;
    while (done < text.size()) {
        long long n = writeAt(fd_, text.data() + done, text.size() - done,
                              static_cast<Offset>(done));
        if (n < 0)
            ioError("cannot write", path_);
        done += static_cast<std::size_t>(n);
    }
    if (syncFile(fd_) != 0)
        ioError("cannot sync", path_);
    remember();
}

} // namespace dp
