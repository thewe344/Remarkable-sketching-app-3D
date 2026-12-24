#pragma once
#include <ctime>
#include <string>
#include <vector>

// The folder of saved sketches, one numbered file each.
class Library {
public:
    struct Entry {
        std::string path;
        int number = 0;
        std::time_t modified = 0;
    };

    explicit Library(std::string directory);  // created if missing

    std::vector<Entry> list() const;  // latest change first
    std::string newPath() const;
    // Moves the sketch to the subfolder "deleted", and back.
    bool remove(const std::string& path) const;
    bool restore(const std::string& path) const;
    // Copies it under a new number. Empty if that failed.
    std::string duplicate(const std::string& path) const;
    const std::string& directory() const { return directory_; }
    static int number(const std::string& path);

private:
    std::string directory_;
};
