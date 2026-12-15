// win_files.h on Linux. Paths are UTF-8 on disk, UTF-32 in std::wstring.

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "hud_contract.h"
#include "win_files.h"

static_assert(sizeof(wchar_t) == 4);

std::wstring Widen(const std::string& utf8) {
    std::wstring wide;
    for (size_t i = 0; i < utf8.size();) {
        uint8_t lead = (uint8_t)utf8[i++];
        int more = lead < 0x80 ? 0 : lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : lead >= 0xC0 ? 1 : -1;
        uint32_t code = more <= 0 ? lead : lead & (0x3Fu >> more);
        if (more < 0 || i + (size_t)more > utf8.size()) {
            wide += (wchar_t)0xFFFD;
            continue;
        }
        for (int k = 0; k < more; k++) {
            code = code << 6 | ((uint8_t)utf8[i++] & 0x3F);
        }
        wide += (wchar_t)code;
    }
    return wide;
}

std::wstring WidenCLibraryPath(const std::string& path) { return Widen(path); }

std::string Narrow(const std::wstring& wide) {
    std::string utf8;
    for (wchar_t c : wide) {
        uint32_t code = (uint32_t)c;
        if (code < 0x80) {
            utf8 += (char)code;
        } else if (code < 0x800) {
            utf8 += (char)(0xC0 | code >> 6);
            utf8 += (char)(0x80 | (code & 0x3F));
        } else if (code < 0x10000) {
            utf8 += (char)(0xE0 | code >> 12);
            utf8 += (char)(0x80 | (code >> 6 & 0x3F));
            utf8 += (char)(0x80 | (code & 0x3F));
        } else {
            utf8 += (char)(0xF0 | code >> 18);
            utf8 += (char)(0x80 | (code >> 12 & 0x3F));
            utf8 += (char)(0x80 | (code >> 6 & 0x3F));
            utf8 += (char)(0x80 | (code & 0x3F));
        }
    }
    return utf8;
}

std::string ErrorText(unsigned long error) {
    return std::string(strerror((int)error)) + " (error " + std::to_string(error) + ")";
}

std::wstring GetEnv(const wchar_t* name) {
    const char* value = getenv(Narrow(name).c_str());
    return value != nullptr ? Widen(value) : L"";
}

std::wstring HudDataFolder() {
    std::wstring data = GetEnv(L"XDG_DATA_HOME");
    if (data.empty() || data[0] != L'/') {
        std::wstring home = GetEnv(L"HOME");
        if (home.empty()) {
            return L"";
        }
        data = home + L"/.local/share";
    }
    return data + L"/" + Widen(kHudDataFolder);
}

bool FileExists(const std::wstring& path) {
    struct stat info;
    return stat(Narrow(path).c_str(), &info) == 0 && !S_ISDIR(info.st_mode);
}

bool DirectoryExists(const std::wstring& path) {
    struct stat info;
    return stat(Narrow(path).c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}

std::wstring FullPath(const std::wstring& path) {
    std::string full = Narrow(path);
    if (full.empty() || full[0] != '/') {
        char* folder = getcwd(nullptr, 0);
        if (folder != nullptr) {
            full = std::string(folder) + "/" + full;
            free(folder);
        }
    }
    // "." and ".." go as text, like GetFullPathNameW.
    std::string clean;
    for (size_t i = 0; i < full.size();) {
        size_t next = std::min(full.find('/', i), full.size());
        std::string part = full.substr(i, next - i);
        if (part == "..") {
            size_t slash = clean.find_last_of('/');
            clean.resize(slash == std::string::npos ? 0 : slash);
        } else if (!part.empty() && part != ".") {
            clean += "/" + part;
        }
        i = next + 1;
    }
    return Widen(clean.empty() ? "/" : clean);
}

bool CreateFolderTree(const std::wstring& path, std::string* error) {
    std::string full = Narrow(FullPath(path));
    int failure = 0;
    for (size_t i = 1; i <= full.size(); i++) {
        if (i == full.size() || full[i] == '/') {
            if (mkdir(full.substr(0, i).c_str(), 0755) != 0 && errno != EEXIST) {
                failure = errno;
            }
        }
    }
    if (!DirectoryExists(Widen(full))) {
        *error = "can't create " + full + ": " + ErrorText((unsigned long)(failure != 0 ? failure : ENOTDIR));
        return false;
    }
    return true;
}

static bool WriteAndRename(const std::wstring& path, const std::wstring& tempPath, const std::string& bytes,
                           bool isReplacing, bool* alreadyThere, std::string* error) {
    std::string target = Narrow(path);
    std::string temp = Narrow(tempPath);
    // A replaced file keeps its permissions.
    struct stat info;
    mode_t mode = isReplacing && stat(target.c_str(), &info) == 0 ? info.st_mode & 07777 : 0644;
    unlink(temp.c_str());
    int file = open(temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, mode);
    if (file < 0) {
        *error = "can't create " + temp + ": " + ErrorText((unsigned long)errno);
        return false;
    }
    size_t done = 0;
    int failure = 0;
    while (failure == 0 && done < bytes.size()) {
        ssize_t written = write(file, bytes.data() + done, bytes.size() - done);
        if (written > 0) {
            done += (size_t)written;
        } else if (written == 0 || errno != EINTR) {
            failure = written == 0 ? EIO : errno;
        }
    }
    if (failure == 0 && (fchmod(file, mode) != 0 || fsync(file) != 0)) {
        failure = errno;
    }
    if (close(file) != 0 && failure == 0) {
        failure = errno;
    }
    if (failure != 0) {
        unlink(temp.c_str());
        *error = "can't write " + temp + ": " + ErrorText((unsigned long)failure);
        return false;
    }
    int result = isReplacing ? rename(temp.c_str(), target.c_str()) : link(temp.c_str(), target.c_str());
    failure = result != 0 ? errno : 0;
    if (!isReplacing || failure != 0) {
        unlink(temp.c_str());
    }
    if (failure != 0) {
        if (alreadyThere != nullptr) {
            *alreadyThere = failure == EEXIST;
        }
        *error = (isReplacing ? "can't replace " : "can't create ") + target + ": " + ErrorText((unsigned long)failure);
        return false;
    }
    return true;
}

bool WriteFileAtomic(const std::wstring& path, const std::wstring& tempPath, const std::string& bytes,
                     std::string* error) {
    return WriteAndRename(path, tempPath, bytes, true, nullptr, error);
}

bool WriteNewFileAtomic(const std::wstring& path, const std::wstring& tempPath, const std::string& bytes,
                        bool* alreadyThere, std::string* error) {
    *alreadyThere = false;
    return WriteAndRename(path, tempPath, bytes, false, alreadyThere, error);
}
