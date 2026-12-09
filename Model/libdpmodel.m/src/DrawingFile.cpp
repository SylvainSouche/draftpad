#include <dp/DrawingFile.h>
#include <dp/Error.h>

#include <cerrno>
#include <cstring>
#include <string>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace dp {

namespace {

[[noreturn]] void ioError(const std::string &what, const std::string &path)
{
    throw Error("io-error", what + " " + path + ": " + std::strerror(errno));
}

long long mtimeOf(const struct stat &st)
{
#if defined(__APPLE__)
    return st.st_mtimespec.tv_sec * 1000000000LL +
           st.st_mtimespec.tv_nsec;
#else
    return st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec;
#endif
}

/// Takes the instance lock of an open file.
// @impl 0f87-6b19-659a-10e1
void lockOrThrow(int fd, const std::string &path)
{
    if (flock(fd, LOCK_EX | LOCK_NB) == 0)
        return;
    int err = errno;
    ::close(fd);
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
        ::close(fd_); // also releases the lock
}

std::unique_ptr<DrawingFile> DrawingFile::open(const std::string &path,
                                               bool readOnly)
{
    int fd = ::open(path.c_str(), readOnly ? O_RDONLY : O_RDWR);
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
    int fd = ::open(path.c_str(), O_RDWR | O_CREAT, 0666);
    if (fd < 0)
        ioError("cannot create", path);
    lockOrThrow(fd, path);
    std::unique_ptr<DrawingFile> f(new DrawingFile(path, fd, false));
    f->remember();
    return f;
}

void DrawingFile::remember()
{
    struct stat st;
    if (::fstat(fd_, &st) != 0)
        ioError("cannot stat", path_);
    mtimeNs_ = mtimeOf(st);
    size_ = st.st_size;
}

// @impl 0f87-6b19-659a-10e1
bool DrawingFile::changedOnDisk() const
{
    struct stat st;
    if (::stat(path_.c_str(), &st) != 0)
        return true; // removed or replaced
    return mtimeOf(st) != mtimeNs_ || st.st_size != size_;
}

nlohmann::json DrawingFile::read()
{
    std::string text;
    char buf[65536];
    off_t at = 0;
    for (;;) {
        ssize_t n = ::pread(fd_, buf, sizeof buf, at);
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
    if (::ftruncate(fd_, 0) != 0)
        ioError("cannot truncate", path_);
    std::size_t done = 0;
    while (done < text.size()) {
        ssize_t n = ::pwrite(fd_, text.data() + done, text.size() - done,
                             static_cast<off_t>(done));
        if (n < 0)
            ioError("cannot write", path_);
        done += static_cast<std::size_t>(n);
    }
    if (::fsync(fd_) != 0)
        ioError("cannot sync", path_);
    remember();
}

} // namespace dp
