#include "streamlog/file.hpp"

namespace streamlog {

void write_file_atomically(const std::filesystem::path& path, std::string_view data) {
    std::filesystem::path temp = path;
    temp += ".tmp";

    File file(temp, File::Mode::Truncate);
    file.write_at(data, 0);
    file.sync();   // the data must be on disk before the rename is
    file.close();  // Windows does not rename files that are open

    std::filesystem::rename(temp, path);
    sync_directory(path.parent_path());
}

}  // namespace streamlog
