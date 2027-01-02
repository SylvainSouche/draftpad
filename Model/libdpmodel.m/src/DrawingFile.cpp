// A drawing file and the lock that keeps other instances off it.
#include <dp/DrawingFile.h>
#include <dp/Error.h>
#include <dp/JsonText.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>

#ifdef _WIN32
// The C runtime's descriptors, and a lock taken through the file's
// handle: what flock, pread and pwrite do elsewhere.
#include <io.h>
#include <process.h>
#include <windows.h>
#else
#include <sys/file.h>
#include <unistd.h>
#ifdef __APPLE__
#include <copyfile.h>
#endif
#endif

namespace dp {

namespace {

#ifdef _WIN32
using Stat = struct _stat64;
using Offset = long long;
int fstatOf(int fd, Stat *st) { return ::_fstat64(fd, st); }
int statOf(const char *path, Stat *st) { return ::_stat64(path, st); }
/// As _open, but the file can be renamed and removed while it is open, as
/// elsewhere: an instance that reads it keeps no other from saving.
int openFile(const char *path, int flags, int = 0)
{
    const DWORD access =
        flags & O_RDWR ? GENERIC_READ | GENERIC_WRITE : GENERIC_READ;
    const DWORD how = !(flags & O_CREAT) ? OPEN_EXISTING
                      : flags & O_EXCL   ? CREATE_NEW
                                         : OPEN_ALWAYS;
    HANDLE h = ::CreateFileA(
        path, access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, how, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE)
        return ::_open_osfhandle(reinterpret_cast<intptr_t>(h),
                                 (flags & O_RDWR) | _O_BINARY |
                                     _O_NOINHERIT);
    switch (::GetLastError()) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
        errno = ENOENT;
        break;
    case ERROR_ACCESS_DENIED:
    case ERROR_SHARING_VIOLATION:
    case ERROR_WRITE_PROTECT:
        errno = EACCES;
        break;
    case ERROR_FILE_EXISTS:
        errno = EEXIST;
        break;
    case ERROR_DISK_FULL:
        errno = ENOSPC;
        break;
    default:
        errno = EIO;
    }
    return -1;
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
int processId() { return ::_getpid(); }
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
/// What stat does not tell here: which file it is, and its names.
bool identityOf(int fd, BY_HANDLE_FILE_INFORMATION *info)
{
    return ::GetFileInformationByHandle(
        reinterpret_cast<HANDLE>(::_get_osfhandle(fd)), info);
}
bool hasOtherNames(int fd)
{
    BY_HANDLE_FILE_INFORMATION info;
    return identityOf(fd, &info) && info.nNumberOfLinks > 1;
}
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
int processId() { return ::getpid(); }
bool tryLock(int fd) { return ::flock(fd, LOCK_EX | LOCK_NB) == 0; }
bool hasOtherNames(int fd)
{
    Stat st;
    return fstatOf(fd, &st) == 0 && st.st_nlink > 1;
}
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

/// Whether an open file is the one at a path.
bool isFileAt(int fd, const std::string &path)
{
#ifdef _WIN32
    const int other = openFile(path.c_str(), O_RDONLY);
    if (other < 0)
        return false;
    BY_HANDLE_FILE_INFORMATION open, there;
    const bool known = identityOf(fd, &open) && identityOf(other, &there);
    closeFile(other);
    return known && open.dwVolumeSerialNumber == there.dwVolumeSerialNumber &&
           open.nFileIndexHigh == there.nFileIndexHigh &&
           open.nFileIndexLow == there.nFileIndexLow;
#else
    Stat open, there;
    return fstatOf(fd, &open) == 0 && statOf(path.c_str(), &there) == 0 &&
           open.st_dev == there.st_dev && open.st_ino == there.st_ino;
#endif
}

/// Opens a file and takes its lock. An instance that saves puts a new file
/// in place: one opened just before is no longer the drawing's.
int openLocked(const std::string &path, int flags, const char *failure)
{
    for (int tries = 0;; ++tries) {
        const int fd = openFile(path.c_str(), flags, 0666);
        if (fd < 0 && errno == EEXIST)
            throw Error("file-exists", path + " exists; force replaces it",
                        {{"path", path}});
        if (fd < 0)
            ioError(failure, path);
        lockOrThrow(fd, path);
        if (isFileAt(fd, path) || tries == 10)
            return fd;
        closeFile(fd);
    }
}

/// Writes a text from the start of a file, to the disk itself.
void writeAll(int fd, const std::string &text, const std::string &path)
{
    std::size_t done = 0;
    while (done < text.size()) {
        const long long n = writeAt(fd, text.data() + done,
                                    text.size() - done,
                                    static_cast<Offset>(done));
        if (n < 0)
            ioError("cannot write", path);
        done += static_cast<std::size_t>(n);
    }
    if (syncFile(fd) != 0)
        ioError("cannot sync", path);
}

/// A file written beside another, to take its place; removed unless it
/// does.
struct Beside {
    std::string path;
    int fd = -1;

    explicit Beside(const std::string &target)
        : path(target + ".saving-" + std::to_string(processId()))
    {
        // One of that name is left from a process that was killed.
        std::remove(path.c_str());
        fd = openFile(path.c_str(), O_RDWR | O_CREAT | O_EXCL, 0600);
    }
    Beside(const Beside &) = delete;
    Beside &operator=(const Beside &) = delete;
    ~Beside()
    {
        const int error = errno; // still to be told
        if (fd >= 0) {
            closeFile(fd);
            std::remove(path.c_str());
        }
        errno = error;
    }
};

/// Gives a file the owner, the permissions and the marks of another.
/// False when it may not have its owner.
bool dressAs(int fd, int like)
{
#ifdef _WIN32
    (void)fd; // replacing a file keeps them
    (void)like;
#else
    Stat st;
    if (fstatOf(like, &st) != 0 || ::fchown(fd, st.st_uid, st.st_gid) != 0 ||
        ::fchmod(fd, st.st_mode & 07777) != 0)
        return false;
#ifdef __APPLE__
    ::fcopyfile(like, fd, nullptr, COPYFILE_XATTR | COPYFILE_ACL);
#endif
#endif
    return true;
}

/// Puts a file written beside in the place of an open one, and returns it
/// open and locked; the other one is closed. Returns -1, with the other one
/// still open, when a program that has it open keeps it from being replaced.
int putInPlace(Beside &made, int old, const std::string &target)
{
#ifdef _WIN32
    closeFile(std::exchange(made.fd, -1)); // it cannot be open meanwhile
    if (!::ReplaceFileA(target.c_str(), made.path.c_str(), nullptr, 0,
                        nullptr, nullptr)) {
        if (::GetFileAttributesA(target.c_str()) != INVALID_FILE_ATTRIBUTES) {
            std::remove(made.path.c_str());
            return -1;
        }
        // Nothing has the name, and what was written is the only copy.
        if (!::MoveFileExA(made.path.c_str(), target.c_str(),
                           MOVEFILE_WRITE_THROUGH))
            throw Error("io-error", "cannot write " + target +
                                        "; the drawing is in " + made.path);
    }
    const int fd = openLocked(target, O_RDWR, "cannot open again");
    closeFile(old);
    return fd;
#else
    if (!tryLock(made.fd) ||
        std::rename(made.path.c_str(), target.c_str()) != 0)
        ioError("cannot replace", target);
    closeFile(old);
    // The new name too is to be on the disk; not every system can.
    const std::string folder =
        std::filesystem::path(target).parent_path().string();
    const int at = openFile(folder.empty() ? "." : folder.c_str(), O_RDONLY);
    if (at >= 0) {
        syncFile(at);
        closeFile(at);
    }
    return std::exchange(made.fd, -1);
#endif
}

} // namespace

DrawingFile::DrawingFile(std::string path, int fd, bool readOnly)
    : path_(std::move(path)), fd_(fd), readOnly_(readOnly)
{
}

DrawingFile::~DrawingFile()
{
    if (fd_ < 0)
        return;
    const bool leave = !unwritten_ || !isAt(path_);
    closeFile(fd_); // also releases the lock
    if (!leave)
        std::remove(path_.c_str());
}

std::unique_ptr<DrawingFile> DrawingFile::open(const std::string &path,
                                               bool readOnly)
{
    const int fd = readOnly ? openFile(path.c_str(), O_RDONLY)
                            : openLocked(path, O_RDWR, "cannot open");
    if (fd < 0)
        ioError("cannot open", path);
    std::unique_ptr<DrawingFile> f(new DrawingFile(path, fd, readOnly));
    f->remember();
    return f;
}

std::unique_ptr<DrawingFile> DrawingFile::create(const std::string &path,
                                                 bool replace)
{
    std::error_code error;
    const bool there = std::filesystem::exists(path, error);
    const int fd = openLocked(
        path, O_RDWR | O_CREAT | (replace ? 0 : O_EXCL), "cannot create");
    std::unique_ptr<DrawingFile> f(new DrawingFile(path, fd, false));
    f->unwritten_ = !there && !error;
    f->remember();
    return f;
}

bool DrawingFile::isAt(const std::string &path) const
{
    return isFileAt(fd_, path);
}

void DrawingFile::readAs(const DrawingFile &reader)
{
    mtimeNs_ = reader.mtimeNs_;
    size_ = reader.size_;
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
        return parseJson(text);
    } catch (const Error &e) {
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
    const std::string text = content.dump(2) + "\n";
    if (!replaceWith(text))
        writeOver(text);
    unwritten_ = false;
    remember();
}

// @impl 0f87-6b38-c1c7-34c0
bool DrawingFile::replaceWith(const std::string &text)
{
    Stat st;
    if (fd_ < 0 || fstatOf(fd_, &st) != 0)
        ioError("cannot stat", path_);
    // Another name of it would be left with the old content.
    if ((st.st_mode & S_IFMT) != S_IFREG ||
        (hasOtherNames(fd_) && isAt(path_)))
        return false;
    // Behind a link, what it leads to: the link stays one.
    std::error_code error;
    const std::filesystem::path real =
        std::filesystem::canonical(path_, error);
    const std::string target = error ? path_ : real.string();
    Beside made(target);
    if (made.fd < 0) {
        // Not allowed there, which says nothing of the file. Anything
        // else, a full disk first, would stop the writing halfway.
        if (errno == EACCES || errno == EPERM || errno == EROFS ||
            errno == ENAMETOOLONG)
            return false;
        ioError("cannot write beside", path_);
    }
    if (!dressAs(made.fd, fd_))
        return false;
    writeAll(made.fd, text, path_);
    const int placed = putInPlace(made, fd_, target);
    if (placed < 0)
        return false;
    fd_ = placed;
    return true;
}

void DrawingFile::writeOver(const std::string &text)
{
    if (!isAt(path_)) // another file now has its name
        throw Error("io-error", path_ + " was replaced; save it elsewhere");
    if (truncateFile(fd_) != 0)
        ioError("cannot truncate", path_);
    writeAll(fd_, text, path_);
}

} // namespace dp
