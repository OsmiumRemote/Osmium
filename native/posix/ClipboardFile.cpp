#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <new>
#include <sys/stat.h>
#include <unistd.h>

namespace {
struct ClipboardFile {
    int descriptor;
    struct stat original;
};

const timespec& Modified(const struct stat& file) {
#ifdef __APPLE__
    return file.st_mtimespec;
#else
    return file.st_mtim;
#endif
}

bool Unchanged(const ClipboardFile& file) {
    struct stat current{};
    if (fstat(file.descriptor, &current) != 0) return false;
    const auto& recorded = file.original;
    // Moving or unlinking the file can change ctime. Readers still own the original inode.
    return current.st_dev == recorded.st_dev && current.st_ino == recorded.st_ino &&
           current.st_size == recorded.st_size && Modified(current).tv_sec == Modified(recorded).tv_sec &&
           Modified(current).tv_nsec == Modified(recorded).tv_nsec;
}
}

extern "C" __attribute__((visibility("default"))) void* OsmiumPosix_OpenClipboardFile(
    const char* path, int64_t size, int64_t modifiedMilliseconds) {
    const int descriptor = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (descriptor < 0) return nullptr;

    struct stat info{};
    if (fstat(descriptor, &info) == 0 && S_ISREG(info.st_mode) && info.st_size == size) {
        const auto& modified = Modified(info);
        if (modified.tv_sec * int64_t{1000} + modified.tv_nsec / 1000000 == modifiedMilliseconds) {
            if (auto* file = new (std::nothrow) ClipboardFile{descriptor, info}) return file;
        }
    }
    close(descriptor);
    return nullptr;
}

extern "C" __attribute__((visibility("default"))) int32_t OsmiumPosix_ReadClipboardFile(
    void* opaque, int64_t offset, uint8_t* bytes, int32_t length) {
    if (!opaque || offset < 0 || length < 0 || (!bytes && length != 0)) return -1;
    const auto& file = *static_cast<ClipboardFile*>(opaque);
    const auto size = file.original.st_size;
    if (offset > size || length > size - offset || !Unchanged(file)) return -1;
    for (int32_t readBytes = 0; readBytes < length;) {
        const auto count = pread(file.descriptor, bytes + readBytes, length - readBytes, offset + readBytes);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return -1;
        readBytes += static_cast<int32_t>(count);
    }
    return (length == 0 || Unchanged(file)) ? length : -1;
}

extern "C" __attribute__((visibility("default"))) void OsmiumPosix_CloseClipboardFile(void* opaque) {
    if (auto* file = static_cast<ClipboardFile*>(opaque)) {
        close(file->descriptor);
        delete file;
    }
}
