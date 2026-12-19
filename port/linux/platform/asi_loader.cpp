// Plugin loading, laid out as Ultimate ASI Loader lays out .asi loading (see
// asi_loader.h): the game folder plus scripts/, plugins/ and update/, the
// [GlobalSets] options of global.ini, and a plugin's InitializeASI export.
//
// A plugin is an arm64 shared library. `dlopen` with RTLD_GLOBAL makes the
// game's symbols (and the plugin's) visible to the plugins loaded after it, as
// Windows' LoadLibrary does.
#include "asi_loader.h"

#include <dirent.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include <algorithm>
#include <string>
#include <vector>

namespace
{

struct Settings
{
    bool load;
    bool scriptsOnly;
    bool recursive;
    bool debug;
    std::vector<std::string> extra;

    Settings() : load(true), scriptsOnly(false), recursive(true), debug(false) {}
};

bool EndsWith(const std::string &text, const char *suffix)
{
    size_t length = strlen(suffix);
    return text.size() >= length && strcasecmp(text.c_str() + text.size() - length, suffix) == 0;
}

bool IsDirectory(const std::string &path)
{
    struct stat info;
    return stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}

bool IsFile(const std::string &path)
{
    struct stat info;
    return stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode);
}

std::string Trim(const std::string &text)
{
    size_t begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos)
        return std::string();
    size_t end = text.find_last_not_of(" \t\r\n");
    return text.substr(begin, end - begin + 1);
}

// global.ini: `key=value` lines under `[GlobalSets]`, as Ultimate ASI Loader's
// own reader takes them. Only the options that mean something here are read;
// the rest of the file is left to plugins.
void ReadGlobalIni(const std::string &path, Settings &settings)
{
    FILE *file = fopen(path.c_str(), "r");
    if (!file)
        return;

    char line[1024];
    bool inGlobalSets = true;  // a key before any section counts, as there
    while (fgets(line, sizeof(line), file)) {
        std::string text = Trim(line);
        if (text.empty() || text[0] == ';' || text[0] == '#')
            continue;
        if (text[0] == '[') {
            size_t close = text.find(']');
            std::string section = text.substr(1, close == std::string::npos ? std::string::npos : close - 1);
            inGlobalSets = strcasecmp(section.c_str(), "GlobalSets") == 0;
            continue;
        }
        if (!inGlobalSets)
            continue;
        size_t equals = text.find('=');
        if (equals == std::string::npos)
            continue;
        std::string key = Trim(text.substr(0, equals));
        std::string value = Trim(text.substr(equals + 1));
        bool on = value != "0" && strcasecmp(value.c_str(), "false") != 0 && strcasecmp(value.c_str(), "no") != 0;

        if (strcasecmp(key.c_str(), "LoadPlugins") == 0)
            settings.load = on;
        else if (strcasecmp(key.c_str(), "LoadFromScriptsOnly") == 0)
            settings.scriptsOnly = on;
        else if (strcasecmp(key.c_str(), "LoadRecursively") == 0)
            settings.recursive = on;
        else if (strcasecmp(key.c_str(), "DebugLog") == 0)
            settings.debug = on;
        else if (strcasecmp(key.c_str(), "LoadExtraPlugins") == 0) {
            size_t start = 0;
            while (start <= value.size()) {
                size_t bar = value.find('|', start);
                std::string one = Trim(value.substr(start, bar == std::string::npos ? std::string::npos : bar - start));
                if (!one.empty())
                    settings.extra.push_back(one);
                if (bar == std::string::npos)
                    break;
                start = bar + 1;
            }
        }
    }
    fclose(file);
}

bool NameBefore(const std::string &a, const std::string &b)
{
    int order = strcasecmp(a.c_str(), b.c_str());
    return order != 0 ? order < 0 : a < b;
}

// The plugins in one folder, by name, so the load order is the same on every
// start and on every phone (readdir's order is neither).
void CollectFolder(const std::string &folder, bool recursive, std::vector<std::string> &files)
{
    DIR *dir = opendir(folder.c_str());
    if (!dir)
        return;

    std::vector<std::string> names;
    std::vector<std::string> folders;
    while (struct dirent *entry = readdir(dir)) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
            continue;
        std::string path = folder + "/" + entry->d_name;
        if (IsDirectory(path)) {
            if (recursive)
                folders.push_back(path);
            continue;
        }
        if (!IsFile(path))
            continue;
        if (EndsWith(path, ".so") || EndsWith(path, ".asi"))
            names.push_back(path);
    }
    closedir(dir);

    std::sort(names.begin(), names.end(), NameBefore);
    files.insert(files.end(), names.begin(), names.end());

    std::sort(folders.begin(), folders.end());
    for (size_t i = 0; i < folders.size(); i++)
        CollectFolder(folders[i], false, files);
}

// Whether the file is an ELF shared library. A Windows .asi is a PE file: its
// first two bytes are "MZ".
bool IsElf(const std::string &path)
{
    FILE *file = fopen(path.c_str(), "rb");
    if (!file)
        return false;
    unsigned char magic[4] = {0, 0, 0, 0};
    size_t got = fread(magic, 1, sizeof(magic), file);
    fclose(file);
    return got == sizeof(magic) && magic[0] == 0x7f && magic[1] == 'E' && magic[2] == 'L' && magic[3] == 'F';
}

// Loads one plugin and calls its InitializeASI, as Ultimate ASI Loader does.
// The handle stays open: the plugin's code is live for the whole session.
bool LoadPlugin(const std::string &path, bool verbose)
{
    if (!IsElf(path)) {
        fprintf(stderr, "asi: %s: a Windows (x86) plugin, skipped: arm64 cannot run it\n", path.c_str());
        return false;
    }

    void *handle = dlopen(path.c_str(), RTLD_NOW | RTLD_GLOBAL);
    if (!handle) {
        fprintf(stderr, "asi: %s: %s\n", path.c_str(), dlerror());
        return false;
    }

    typedef void (*InitializeFunction)(void);
    InitializeFunction initialize = (InitializeFunction)dlsym(handle, "InitializeASI");
    if (!initialize) {
        fprintf(stderr, "asi: %s: no InitializeASI export, skipped\n", path.c_str());
        return false;
    }

    if (verbose)
        fprintf(stderr, "asi: %s: InitializeASI\n", path.c_str());
    initialize();
    fprintf(stderr, "asi: %s loaded\n", path.c_str());
    return true;
}

} // namespace

void PortAsiLoaderInitialise()
{
    Settings settings;
    ReadGlobalIni("global.ini", settings);

    static const char *const pluginFolders[] = {"scripts", "plugins", "update", "modloader"};
    // global.ini may also sit in the plugin folders; later files win
    for (size_t i = 0; i < sizeof(pluginFolders) / sizeof(pluginFolders[0]); i++)
        ReadGlobalIni(std::string(pluginFolders[i]) + "/global.ini", settings);

    if (!settings.load) {
        fprintf(stderr, "asi: plugin loading is off (global.ini LoadPlugins=0)\n");
        return;
    }

    std::vector<std::string> files;

    // LoadExtraPlugins: loaded first, as there
    for (size_t i = 0; i < settings.extra.size(); i++) {
        std::string path = settings.extra[i];
        for (size_t j = 0; j < path.size(); j++)
            if (path[j] == '\\')
                path[j] = '/';
        if (IsFile(path))
            files.push_back(path);
        else if (settings.debug)
            fprintf(stderr, "asi: LoadExtraPlugins: %s: not found\n", path.c_str());
    }

    // the loader's own folder: the game's, unless LoadFromScriptsOnly
    if (!settings.scriptsOnly)
        CollectFolder(".", false, files);

    for (size_t i = 0; i < sizeof(pluginFolders) / sizeof(pluginFolders[0]); i++) {
        if (!IsDirectory(pluginFolders[i]))
            continue;
        CollectFolder(pluginFolders[i], settings.recursive, files);
    }

    if (files.empty()) {
        if (settings.debug)
            fprintf(stderr, "asi: no plugins\n");
        return;
    }

    int loaded = 0;
    for (size_t i = 0; i < files.size(); i++)
        if (LoadPlugin(files[i], settings.debug))
            loaded++;
    fprintf(stderr, "asi: %d plugin%s loaded of %d found\n", loaded, loaded == 1 ? "" : "s", (int)files.size());
}
