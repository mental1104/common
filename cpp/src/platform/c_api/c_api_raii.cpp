#include "mental1104/platform/c_api/c_api_raii.h"

namespace mental1104 {

#if !M1104_OS_WINDOWS

unique_fd::~unique_fd() noexcept { this->reset(); }

void unique_fd::reset(int fd) noexcept {
    if (this->fd_ != fd) {
        this->close_current();
        this->fd_ = fd;
    }
}

void unique_fd::close_current() noexcept {
    if (this->fd_ >= 0) {
        (void)::close(this->fd_);
    }
}

#endif  // !defined(_WIN32)

unique_file::~unique_file() noexcept { this->reset(); }

void unique_file::reset(std::FILE *file) noexcept {
    if (this->file_ != file) {
        this->close_current();
        this->file_ = file;
    }
}

void unique_file::close_current() noexcept {
    if (this->file_ != NULL) {
        (void)std::fclose(this->file_);
    }
}

unique_file open_file(const char *path, const char *mode) noexcept {
#if defined(_MSC_VER)
    std::FILE *file = NULL;
    if (fopen_s(&file, path, mode) != 0) {
        file = NULL;
    }
    return unique_file(file);
#else
    return unique_file(std::fopen(path, mode));
#endif
}

}  // namespace mental1104
