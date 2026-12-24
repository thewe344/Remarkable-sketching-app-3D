#include "app/library.h"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>

#include "render/export.h"

namespace {
constexpr char kNameFormat[] = "sketch-%04d.orbl";

std::string nameOf(int number) {
    char name[40];
    std::snprintf(name, sizeof name, kNameFormat, number);
    return name;
}

// 0 if it is not the name of a sketch.
int numberOf(const std::string& name) {
    int number = 0;
    if (std::sscanf(name.c_str(), "sketch-%d", &number) != 1 || number <= 0) return 0;
    return nameOf(number) == name ? number : 0;
}

void makeDirectories(const std::string& path) {
    for (size_t slash = path.find('/', 1); slash != std::string::npos; slash = path.find('/', slash + 1))
        mkdir(path.substr(0, slash).c_str(), 0755);
    mkdir(path.c_str(), 0755);
}

int highestNumber(const std::string& directory) {
    int highest = 0;
    if (DIR* dir = opendir(directory.c_str())) {
        while (dirent* e = readdir(dir)) highest = std::max(highest, numberOf(e->d_name));
        closedir(dir);
    }
    return highest;
}
}  // namespace

Library::Library(std::string directory) : directory_(std::move(directory)) {
    makeDirectories(directory_ + "/deleted");
    makeDirectories(directory_ + "/exports");
}

std::vector<Library::Entry> Library::list() const {
    std::vector<Entry> entries;
    if (DIR* dir = opendir(directory_.c_str())) {
        while (dirent* e = readdir(dir)) {
            Entry entry{directory_ + "/" + e->d_name, numberOf(e->d_name), 0};
            struct stat info;
            if (!entry.number || stat(entry.path.c_str(), &info) != 0) continue;
            entry.modified = info.st_mtime;
            entries.push_back(entry);
        }
        closedir(dir);
    }
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        return a.modified != b.modified ? a.modified > b.modified : a.number > b.number;
    });
    return entries;
}

std::string Library::newPath() const {
    // Deleted numbers are not used again, so nothing in "deleted" is ever overwritten.
    int number = std::max(highestNumber(directory_), highestNumber(directory_ + "/deleted")) + 1;
    return directory_ + "/" + nameOf(number);
}

bool Library::remove(const std::string& path) const {
    std::string name = path.substr(path.rfind('/') + 1);
    return std::rename(path.c_str(), (directory_ + "/deleted/" + name).c_str()) == 0;
}

bool Library::restore(const std::string& path) const {
    std::string name = path.substr(path.rfind('/') + 1);
    return std::rename((directory_ + "/deleted/" + name).c_str(), path.c_str()) == 0;
}

std::string Library::duplicate(const std::string& path) const {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::string data{std::istreambuf_iterator<char>(in), {}}, copy = newPath();
    return writeFile(copy, data) ? copy : std::string{};
}

int Library::number(const std::string& path) { return numberOf(path.substr(path.rfind('/') + 1)); }
