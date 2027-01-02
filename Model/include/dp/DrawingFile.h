/// @file DrawingFile.h
/// A drawing file on disk, locked while an instance has it open.
#pragma once

#include <dp/Export.h>

#include <nlohmann/json.hpp>

#include <memory>
#include <string>

namespace dp {

/// A drawing file held open by this instance.
///
/// Opening for writing takes an exclusive lock: another instance that
/// opens the file is told it is in use and may open it read-only.
/// Before writing, the file is checked against what was read, and a
/// change made on disk meanwhile is reported.
class DP_API DrawingFile {
public:
    /// Opens an existing file.
    /// @param path     the file
    /// @param readOnly open without locking, and refuse to write
    /// @throws dp::Error "file-in-use" when another instance holds it,
    ///         "io-error" when it cannot be opened
    static std::unique_ptr<DrawingFile> open(const std::string &path,
                                             bool readOnly);

    /// Creates a file, or takes over an existing one, for writing. One
    /// that is created and never written is removed with the object.
    /// @param replace whether a file already there is taken over
    /// @throws dp::Error "file-exists", "file-in-use" or "io-error"
    static std::unique_ptr<DrawingFile> create(const std::string &path,
                                               bool replace = true);

    ~DrawingFile();
    DrawingFile(const DrawingFile &) = delete;
    DrawingFile &operator=(const DrawingFile &) = delete;

    /// The path of the file.
    const std::string &path() const { return path_; }

    /// True when what is at a path is this very file, however named.
    bool isAt(const std::string &path) const;

    /// True when opened read-only.
    bool readOnly() const { return readOnly_; }

    /// Reads and parses the file.
    /// @throws dp::Error "io-error" or "bad-file"
    nlohmann::json read();

    /// Takes the file as just read through another object: what that one
    /// read is no change on disk.
    void readAs(const DrawingFile &reader);

    /// True when the file changed on disk since it was last read or
    /// written by this instance.
    bool changedOnDisk() const;

    /// Writes the file: whole, or not at all. It is written beside, then
    /// put in its place. It is written over where no file can be made beside
    /// it, when it has several names, and when another program keeps it from
    /// being replaced (on Windows).
    /// @param content the document
    /// @param force   write even if the file changed on disk
    /// @throws dp::Error "read-only", "file-changed" or "io-error"
    void write(const nlohmann::json &content, bool force);

private:
    DrawingFile(std::string path, int fd, bool readOnly);
    void remember();
    void writeOver(const std::string &text);
    bool replaceWith(const std::string &text);

    std::string path_;
    int fd_;
    bool readOnly_;
    bool unwritten_ = false; ///< Created here, with nothing in it yet.
    long long mtimeNs_ = 0;
    long long size_ = 0;
};

} // namespace dp
