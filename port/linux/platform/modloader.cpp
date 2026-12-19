// The player's modloader folder (see modloader.h). A scan of the folder and a
// small GTA IMG writer: the game already knows how to read an image, so loose
// models need no streaming code of their own, and the files it opens by name
// are diverted by the platform's fopen/CreateFileA hooks.
#include "modloader.h"

#include "platform.h"

#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

// the compat header renames these to the port's own; this file works with the
// CRT's directly (it is not the game, and its paths are already POSIX)
#undef fopen
#undef chdir
#undef mkdir

namespace {

// The game's own top-level folders: a mod folder's path from one of these on is
// the game path it replaces (modloader/MyMod/data/handling.cfg -> data/handling.cfg)
const char *const gameFolders[] = {"models", "data", "audio", "anim", "text", "movies"};

// The extensions the game streams out of an IMG. The rest of a mod is a file
// the game opens itself and the overrides handle.
bool ArchiveFile(const std::string &name)
{
    size_t dot = name.rfind('.');
    if (dot == std::string::npos)
        return false;
    std::string extension = name.substr(dot + 1);
    return extension == "dff" || extension == "txd" || extension == "col" || extension == "ipl" ||
           extension == "ifp" || extension == "rrr";
}

// A loose .ipl can be a text map (which the game opens by name) or a binary
// streamed map. Only the binary one belongs in the image: a text IPL packed
// under a name the game streams would be read as binary and crash.
bool IsBinaryIpl(const std::string &path)
{
    FILE *file = fopen(path.c_str(), "rb");
    if (!file)
        return false;
    char magic[4] = "";
    size_t got = fread(magic, 1, 4, file);
    fclose(file);
    return got == 4 && memcmp(magic, "bnry", 4) == 0;
}

// The file goes into models/modloader.img: a streamed model, texture,
// collision, animation or binary map.
bool Packable(const std::string &name, const std::string &path)
{
    if (!ArchiveFile(name))
        return false;
    if (name.size() >= 4 && name.compare(name.size() - 4, 4, ".ipl") == 0)
        return IsBinaryIpl(path);
    return true;
}

// PC code: an ASI plugin (modloader's, CLEO's, Silent's ASI Loader's) or a
// CLEO script. arm64 Android can't run x86 Windows DLLs, so these are counted
// and reported rather than loaded.
bool PluginFile(const std::string &name)
{
    size_t dot = name.rfind('.');
    if (dot == std::string::npos)
        return false;
    std::string extension = name.substr(dot + 1);
    return extension == "asi" || extension == "cs" || extension == "cm" || extension == "cleo";
}

struct ImageEntry {
    std::string name;  // the archive's directory name, lowercase
    std::string path;  // the mod's file
    unsigned long long bytes;
    unsigned long sector;  // where the data starts, in 2048-byte sectors
    unsigned long count;   // its size in sectors
};

struct Mods {
    std::map<std::string, std::string> byPath;   // "data/handling.cfg" -> mod file
    std::map<std::string, std::string> byBase;   // "handling.cfg" -> mod file
    std::map<std::string, std::string> models;   // "infernus.dff" -> mod file
    // data files a mod ships only part of: every mod's copy, in load order
    std::map<std::string, std::vector<std::string> > merge;  // "data/handling.cfg" -> mod files
    // text overrides from .fxt files (PC CLEO/modloader text): KEY -> value
    std::map<std::string, std::string> fxt;
    std::string image;                           // what PortModLoaderImageName returns
    bool ready;

    Mods() : ready(false) {}
};

Mods &TheMods()
{
    static Mods mods;
    return mods;
}

std::string BaseName(const std::string &path)
{
    size_t slash = path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

// The game's path as written (any case, backslashes) in the form the maps use:
// forward slashes, lowercase
std::string Normalise(const std::string &path)
{
    std::string result;
    result.reserve(path.size());
    for (size_t i = 0; i < path.size(); i++) {
        char c = path[i];
        if (c == '\\')
            c = '/';
        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
        result += c;
    }
    while (result.size() > 2 && result[0] == '.' && result[1] == '/')
        result.erase(0, 2);
    return result;
}

bool PathBefore(const std::string &a, const std::string &b)
{
    int order = strcasecmp(a.c_str(), b.c_str());
    return order != 0 ? order < 0 : a < b;
}

void CollectFiles(const std::string &folder, std::vector<std::string> &files)
{
    DIR *dir = opendir(folder.c_str());
    if (!dir)
        return;
    while (struct dirent *entry = readdir(dir)) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
            continue;
        std::string path = folder + "/" + entry->d_name;
        struct stat info;
        if (lstat(path.c_str(), &info) != 0)
            continue;
        if (S_ISDIR(info.st_mode))
            CollectFiles(path, files);
        else if (S_ISREG(info.st_mode))
            files.push_back(path);
    }
    closedir(dir);
}

void Mix(unsigned long long &hash, const std::string &text)
{
    for (size_t i = 0; i < text.size(); i++) {
        hash ^= (unsigned char)text[i];
        hash *= 1099511628211ULL;
    }
    hash ^= (unsigned char)'\n';
    hash *= 1099511628211ULL;
}

void Mix(unsigned long long &hash, unsigned long long value)
{
    for (int i = 0; i < 8; i++) {
        hash ^= (value >> (i * 8)) & 0xff;
        hash *= 1099511628211ULL;
    }
}

// The game path a mod file replaces, or "": the path from the first component
// that names one of the game's folders (".../data/maps/x.ipl" -> "data/maps/x.ipl")
std::string GamePathOf(const std::string &underModloader)
{
    std::string path = Normalise(underModloader);
    size_t start = 0;
    while (start < path.size()) {
        size_t end = path.find('/', start);
        std::string part = path.substr(start, end == std::string::npos ? std::string::npos : end - start);
        for (size_t i = 0; i < sizeof(gameFolders) / sizeof(gameFolders[0]); i++)
            if (part == gameFolders[i])
                return path.substr(start);
        if (end == std::string::npos)
            break;
        start = end + 1;
    }
    return std::string();
}

void Put32(unsigned char *to, uint32_t value)
{
    to[0] = (unsigned char)(value & 0xff);
    to[1] = (unsigned char)((value >> 8) & 0xff);
    to[2] = (unsigned char)((value >> 16) & 0xff);
    to[3] = (unsigned char)((value >> 24) & 0xff);
}

void Put16(unsigned char *to, unsigned int value)
{
    to[0] = (unsigned char)(value & 0xff);
    to[1] = (unsigned char)((value >> 8) & 0xff);
}

bool StampMatches(const std::string &image, const std::string &signature)
{
    struct stat info;
    if (stat(image.c_str(), &info) != 0 || !S_ISREG(info.st_mode) || info.st_size == 0)
        return false;
    std::string stamp = image + ".stamp";
    FILE *file = fopen(stamp.c_str(), "rb");
    if (!file)
        return false;
    char text[64] = "";
    size_t got = fread(text, 1, sizeof(text) - 1, file);
    fclose(file);
    text[got] = '\0';
    return signature == text;
}

bool WriteStamp(const std::string &image, const std::string &signature)
{
    std::string stamp = image + ".stamp";
    FILE *file = fopen(stamp.c_str(), "wb");
    if (!file)
        return false;
    bool ok = fwrite(signature.c_str(), 1, signature.size(), file) == signature.size();
    fclose(file);
    if (!ok)
        unlink(stamp.c_str());
    return ok;
}

// Writes the mods' models as a GTA IMG: VER2, the directory, then each file at
// a 2048-byte sector boundary. Uncompressed entries leave "size in archive"
// zero, as gta3.img's do, so the streaming code reads directory size as the
// sector count (FileLoader_overlay.cpp, LoadCdDirectory).
bool WriteImage(const std::string &path, const std::map<std::string, std::string> &models)
{
    std::vector<ImageEntry> entries;
    for (std::map<std::string, std::string>::const_iterator it = models.begin(); it != models.end(); ++it) {
        struct stat info;
        if (stat(it->second.c_str(), &info) != 0 || !S_ISREG(info.st_mode) || info.st_size <= 0)
            continue;
        if (it->first.size() >= 24) {
            fprintf(stderr, "modloader: %s: name too long for an IMG entry, skipped\n", it->first.c_str());
            continue;
        }
        ImageEntry entry;
        entry.name = it->first;
        entry.path = it->second;
        entry.bytes = (unsigned long long)info.st_size;
        entry.sector = 0;
        entry.count = (unsigned long)((entry.bytes + 2047) / 2048);
        if (entry.count == 0 || entry.count > 0xffff) {
            fprintf(stderr, "modloader: %s: %llu bytes is too big for one IMG entry, skipped\n", entry.name.c_str(),
                    entry.bytes);
            continue;
        }
        entries.push_back(entry);
    }

    if (entries.empty())
        return false;

    unsigned long long dataStart = 8 + (unsigned long long)entries.size() * 32;
    dataStart = (dataStart + 2047) & ~2047ULL;
    unsigned long long offset = dataStart;
    for (size_t i = 0; i < entries.size(); i++) {
        entries[i].sector = (unsigned long)(offset / 2048);
        offset += (unsigned long long)entries[i].count * 2048;
    }
    if (offset > 0xffffffffULL) {
        fprintf(stderr, "modloader: the models add up to more than 4 GB, no image written\n");
        return false;
    }

    std::string temporary = path + ".tmp";
    FILE *out = fopen(temporary.c_str(), "wb");
    if (!out) {
        fprintf(stderr, "modloader: cannot write %s: %s\n", temporary.c_str(), strerror(errno));
        return false;
    }

    bool ok = true;
    unsigned char header[8];
    memcpy(header, "VER2", 4);
    Put32(header + 4, (uint32_t)entries.size());
    if (fwrite(header, 1, sizeof(header), out) != sizeof(header))
        ok = false;

    for (size_t i = 0; ok && i < entries.size(); i++) {
        unsigned char item[32];
        memset(item, 0, sizeof(item));
        Put32(item, (uint32_t)entries[i].sector);
        Put16(item + 4, (unsigned int)entries[i].count);
        Put16(item + 6, 0);  // size in archive: 0, the file is not compressed
        memcpy(item + 8, entries[i].name.c_str(), entries[i].name.size());
        if (fwrite(item, 1, sizeof(item), out) != sizeof(item))
            ok = false;
    }

    // the directory ends at the first sector
    static const unsigned char zeros[2048] = {0};
    unsigned long long written = 8 + (unsigned long long)entries.size() * 32;
    while (ok && written < dataStart) {
        size_t chunk = (size_t)(dataStart - written);
        if (chunk > sizeof(zeros))
            chunk = sizeof(zeros);
        if (fwrite(zeros, 1, chunk, out) != chunk)
            ok = false;
        written += chunk;
    }

    for (size_t i = 0; ok && i < entries.size(); i++) {
        FILE *in = fopen(entries[i].path.c_str(), "rb");
        if (!in) {
            fprintf(stderr, "modloader: cannot read %s: %s\n", entries[i].path.c_str(), strerror(errno));
            ok = false;
            break;
        }
        char buffer[65536];
        unsigned long long copied = 0;
        while (ok) {
            size_t got = fread(buffer, 1, sizeof(buffer), in);
            if (got == 0)
                break;
            if (fwrite(buffer, 1, got, out) != got)
                ok = false;
            copied += got;
        }
        fclose(in);
        if (copied != entries[i].bytes) {
            fprintf(stderr, "modloader: %s changed while it was being packed\n", entries[i].path.c_str());
            ok = false;
        }
        unsigned long long padded = (unsigned long long)entries[i].count * 2048;
        while (ok && copied < padded) {
            size_t chunk = (size_t)(padded - copied);
            if (chunk > sizeof(zeros))
                chunk = sizeof(zeros);
            if (fwrite(zeros, 1, chunk, out) != chunk)
                ok = false;
            copied += chunk;
        }
    }

    if (fclose(out) != 0)
        ok = false;
    if (!ok) {
        unlink(temporary.c_str());
        return false;
    }
    if (rename(temporary.c_str(), path.c_str()) != 0) {
        fprintf(stderr, "modloader: cannot put %s in place: %s\n", path.c_str(), strerror(errno));
        unlink(temporary.c_str());
        return false;
    }
    return true;
}

void RemoveOldImage(const std::string &image)
{
    unlink(image.c_str());
    unlink((image + ".stamp").c_str());
}

// ---- data-file merging (PC modloader's std.data) --------------------------
// A mod may ship only the lines it changes: one car in handling.cfg, one IMG
// line in gta.dat. Replacing the whole file would lose the game's other lines,
// so for the flat "name + values" files the port merges the mod's lines into
// the game's file and hands the game a merged copy. Structured files (IDE, IPL,
// timecyc, water, plants, popcycle) are still replaced whole: their syntax is
// not line-independent, and mods ship them complete.

std::string TrimText(const std::string &text)
{
    size_t start = 0, end = text.size();
    while (start < end && (unsigned char)text[start] <= ' ')
        start++;
    while (end > start && (unsigned char)text[end - 1] <= ' ')
        end--;
    return text.substr(start, end - start);
}

std::string LowerText(std::string text)
{
    for (size_t i = 0; i < text.size(); i++)
        if (text[i] >= 'A' && text[i] <= 'Z')
            text[i] = (char)(text[i] - 'A' + 'a');
    return text;
}

bool FxtFile(const std::string &name)
{
    size_t dot = name.rfind('.');
    if (dot == std::string::npos)
        return false;
    return LowerText(name.substr(dot + 1)) == "fxt";
}

// A .fxt line is "KEY<TAB or space>text" (or "KEY text"). '#' / ';' comment
// lines and blank lines are ignored. The key is lowercased for lookup.
bool ParseFxtLine(const std::string &line, std::string &key, std::string &value)
{
    // strip UTF-8 BOM on the first line
    std::string text = line;
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB &&
        (unsigned char)text[2] == 0xBF)
        text.erase(0, 3);
    text = TrimText(text);
    if (text.empty() || text[0] == '#' || text[0] == ';' || text[0] == '/' || text[0] == '[')
        return false;
    size_t split = text.find_first_of(" \t");
    if (split == std::string::npos || split == 0)
        return false;
    key = LowerText(text.substr(0, split));
    size_t v = split;
    while (v < text.size() && (text[v] == ' ' || text[v] == '\t'))
        v++;
    value = text.substr(v);
    while (!value.empty() && (value[value.size() - 1] == '\r' || value[value.size() - 1] == '\n'))
        value.erase(value.size() - 1);
    return !key.empty();
}

int LoadFxtFile(const std::string &path, std::map<std::string, std::string> &out)
{
    FILE *file = fopen(path.c_str(), "rb");
    if (!file)
        return 0;
    std::string all;
    char buffer[4096];
    size_t got;
    while ((got = fread(buffer, 1, sizeof(buffer), file)) > 0)
        all.append(buffer, got);
    fclose(file);
    int added = 0;
    size_t startp = 0;
    while (startp < all.size()) {
        size_t end = all.find('\n', startp);
        std::string line = all.substr(startp, end == std::string::npos ? std::string::npos : end - startp);
        if (!line.empty() && line[line.size() - 1] == '\r')
            line.erase(line.size() - 1);
        std::string key, value;
        if (ParseFxtLine(line, key, value)) {
            out[key] = value;
            added++;
        }
        if (end == std::string::npos)
            break;
        startp = end + 1;
    }
    return added;
}

bool SkippedLine(const std::string &line)
{
    std::string text = TrimText(line);
    return text.empty() || text[0] == ';' || text[0] == '#';
}

// The line's key: the first token, so a mod's INFERNUS line replaces the
// game's INFERNUS line. gta.dat's directives are keyed by the whole line.
std::string MergeKey(const std::string &line)
{
    std::string text = TrimText(line);
    if (!text.empty() && text[0] == '$')
        text.erase(0, 1);
    size_t end = 0;
    while (end < text.size() && (unsigned char)text[end] > ' ' && text[end] != ',' && text[end] != ';')
        end++;
    return LowerText(text.substr(0, end));
}

// A whole-line key for gta.dat/default.dat: case, leading and trailing spaces
// and runs of spaces do not make two directives different, so a mod shipping a
// complete gta.dat does not add the game's own IDE/IPL/IMG lines a second time.
std::string LineKey(const std::string &line)
{
    std::string text = TrimText(line);
    std::string key;
    bool space = false;
    for (size_t i = 0; i < text.size(); i++) {
        unsigned char c = (unsigned char)text[i];
        if (c <= ' ') {
            space = !key.empty();
            continue;
        }
        if (space) {
            key += ' ';
            space = false;
        }
        key += (char)(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    }
    return key;
}

// The flat data files whose lines are independent, so a mod's lines can be
// merged into the game's. Everything else is a whole-file replacement.
//
// Only files whose lines are independent are merged: one line per entry, no
// section headers, no end-of-file marker. weapon.dat, melee.dat, carmods.dat,
// object.dat and fistfite.dat have multi-line or sectioned entries, so a
// line-by-line merge would mangle them; a mod that changes them ships the
// whole file, and the whole-file override already handles that.
bool MergeableFile(const std::string &gamePath)
{
    if (gamePath.compare(0, 5, "data/") != 0)
        return false;
    // Flat, line-independent data files: a mod can ship only the lines it changes.
    // Sectioned/multi-line formats (weapon.dat, melee.dat, carmods.dat, object.dat,
    // fistfite.dat, clothes.dat, timecyc, IDE/IPL, water, plants, popcycle...) are
    // intentionally NOT merged line-by-line here; a mod should ship them whole and
    // the normal file override will replace them.
    static const char *const names[] = {
        "gta.dat", "default.dat",
        "handling.cfg", "pedstats.dat", "pedgrp.dat",
        "carcols.dat", "cargrp.dat", "vehiclemods.dat",
        "ar_stats.dat", "shopping.dat", "statdisp.dat",
        "surface.dat", "surfinfo.dat", "surfaud.dat",
        "ped.dat",
    };
    std::string base = BaseName(gamePath);
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (base == names[i])
            return true;
    return false;
}

bool ReadLines(const std::string &path, std::vector<std::string> &lines)
{
    FILE *file = fopen(path.c_str(), "rb");
    if (!file)
        return false;
    std::string all;
    char buffer[8192];
    size_t got;
    while ((got = fread(buffer, 1, sizeof(buffer), file)) > 0)
        all.append(buffer, got);
    fclose(file);
    size_t start = 0;
    while (start < all.size()) {
        size_t end = all.find('\n', start);
        std::string line = all.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!line.empty() && line[line.size() - 1] == '\r')
            line.erase(line.size() - 1);
        lines.push_back(line);
        if (end == std::string::npos)
            break;
        start = end + 1;
    }
    return true;
}

std::string AbsolutePath(const std::string &base, const std::string &path)
{
    if (path.empty() || path[0] == '/')
        return path;
    return base + "/" + path;
}

// "data/handling.cfg" -> "data_handling.cfg", a name that cannot collide with
// another data file's
std::string MergedName(const std::string &gamePath)
{
    std::string name;
    for (size_t i = 0; i < gamePath.size(); i++)
        name += gamePath[i] == '/' ? '_' : gamePath[i];
    return name;
}

// Merges the game's file and every mod's copy, in load order, into outPath.
// False when no mod line differs from the game's (the game's file is already
// right, and a partial mod file must not be used instead).
bool MergeDataFile(const std::string &base, const std::string &gamePath,
                   const std::vector<std::string> &modFiles, const std::string &outFolder,
                   std::string &outPath)
{
    bool wholeLineKey = BaseName(gamePath) == "gta.dat" || BaseName(gamePath) == "default.dat";

    std::vector<std::string> lines;
    ReadLines(AbsolutePath(base, ResolvePath(gamePath.c_str())), lines);

    std::map<std::string, size_t> index;
    for (size_t i = 0; i < lines.size(); i++) {
        if (SkippedLine(lines[i]))
            continue;
        std::string key = wholeLineKey ? LineKey(lines[i]) : MergeKey(lines[i]);
        if (!key.empty() && index.find(key) == index.end())
            index[key] = i;
    }

    bool changed = false;
    for (size_t m = 0; m < modFiles.size(); m++) {
        std::vector<std::string> modLines;
        if (!ReadLines(modFiles[m], modLines))
            continue;
        for (size_t i = 0; i < modLines.size(); i++) {
            if (SkippedLine(modLines[i]))
                continue;
            std::string key = wholeLineKey ? LineKey(modLines[i]) : MergeKey(modLines[i]);
            if (key.empty())
                continue;
            std::map<std::string, size_t>::iterator it = index.find(key);
            if (it != index.end()) {
                if (lines[it->second] != modLines[i])
                    changed = true;
                lines[it->second] = modLines[i];
            } else {
                index[key] = lines.size();
                lines.push_back(modLines[i]);
                changed = true;
            }
        }
    }
    if (!changed)
        return false;

    if (mkdir(outFolder.c_str(), 0755) != 0 && errno != EEXIST) {
        fprintf(stderr, "modloader: cannot create %s: %s\n", outFolder.c_str(), strerror(errno));
        return false;
    }

    std::string path = outFolder + "/" + MergedName(gamePath);
    std::string temporary = path + ".tmp";
    FILE *file = fopen(temporary.c_str(), "wb");
    if (!file) {
        fprintf(stderr, "modloader: cannot write %s: %s\n", temporary.c_str(), strerror(errno));
        return false;
    }
    bool ok = true;
    for (size_t i = 0; i < lines.size() && ok; i++) {
        if (fwrite(lines[i].data(), 1, lines[i].size(), file) != lines[i].size() || fputc('\n', file) == EOF)
            ok = false;
    }
    if (fclose(file) != 0)
        ok = false;
    if (!ok || rename(temporary.c_str(), path.c_str()) != 0) {
        fprintf(stderr, "modloader: cannot put %s in place: %s\n", path.c_str(), strerror(errno));
        unlink(temporary.c_str());
        return false;
    }
    outPath = path;
    return true;
}

// ---- modloader.ini (PC modloader's priority and disable list) --------------
// PC modloader writes a modloader.ini in the modloader folder with, among
// other things, the load priority of each mod and the ones the player turned
// off. The port reads the two sections that matter for loading files:
//
//   [Profiles.Default.Priority]      MyMod = 50    (higher loads later, wins)
//   [Profiles.Default.IgnoreMods]    MyMod = 1     (the mod is skipped)
//
// The older top-level [Priority]/[IgnoreMods] names are accepted too. A mod is
// named by its folder under modloader/, or by its file name (without the
// extension) for a file at the folder's root.
struct ModSettings
{
    std::map<std::string, int> priority;
    std::set<std::string> ignored;
    bool found;

    ModSettings() : found(false) {}
};

// "MyMod/data/handling.cfg" -> "mymod"; "infernus.dff" -> "infernus"
std::string ModNameOf(const std::string &relative)
{
    size_t slash = relative.find('/');
    if (slash != std::string::npos)
        return LowerText(relative.substr(0, slash));
    std::string name = relative;
    size_t dot = name.rfind('.');
    if (dot != std::string::npos)
        name.erase(dot);
    return LowerText(name);
}

bool Truthy(const std::string &value)
{
    std::string text = LowerText(TrimText(value));
    return !text.empty() && text != "0" && text != "false" && text != "no" && text != "off";
}

ModSettings ReadModSettings(const std::string &path)
{
    ModSettings settings;
    std::vector<std::string> lines;
    if (!ReadLines(path, lines))
        return settings;
    settings.found = true;

    std::string section;
    for (size_t i = 0; i < lines.size(); i++) {
        std::string text = TrimText(lines[i]);
        if (text.empty() || text[0] == ';' || text[0] == '#')
            continue;
        if (text[0] == '[' && text[text.size() - 1] == ']') {
            section = LowerText(TrimText(text.substr(1, text.size() - 2)));
            continue;
        }
        size_t equals = text.find('=');
        if (equals == std::string::npos)
            continue;
        std::string key = LowerText(TrimText(text.substr(0, equals)));
        std::string value = TrimText(text.substr(equals + 1));
        if (key.empty())
            continue;

        if (section == "priority" || section == "profiles.default.priority")
            settings.priority[key] = (int)strtol(value.c_str(), NULL, 0);
        else if ((section == "ignoremods" || section == "profiles.default.ignoremods") && Truthy(value))
            settings.ignored.insert(key);
    }
    return settings;
}

struct ModFile
{
    int priority;
    std::string path;
};

bool ModFileBefore(const ModFile &a, const ModFile &b)
{
    if (a.priority != b.priority)
        return a.priority < b.priority;
    return PathBefore(a.path, b.path);
}

}  // namespace

void PortModLoaderInitialise()
{
    Mods &mods = TheMods();
    mods.byPath.clear();
    mods.byBase.clear();
    mods.models.clear();
    mods.merge.clear();
    mods.fxt.clear();
    mods.image.clear();
    mods.ready = false;

    char working[4096];
    if (!getcwd(working, sizeof(working))) {
        fprintf(stderr, "modloader: cannot read the working folder: %s\n", strerror(errno));
        return;
    }
    std::string base(working);

    // Scan both "modloader" and "cleo" folders (common mod layouts).
    std::vector<std::string> roots;
    const char *rootNames[] = {"modloader", "cleo"};
    for (size_t r = 0; r < sizeof(rootNames) / sizeof(rootNames[0]); r++) {
        std::string found = ResolvePath(rootNames[r]);
        if (found.empty() || (found.size() == 1 && found[0] == '/'))
            continue;
        std::string root = found[0] == '/' ? found : base + "/" + found;
        DIR *test = opendir(root.c_str());
        if (!test)
            continue;
        closedir(test);
        roots.push_back(root);
    }
    if (roots.empty()) {
        mods.ready = true;
        return;
    }

    // modloader.ini is read from the main modloader folder (PC modloader format)
    ModSettings settings;
    {
        std::string iniRoot = roots[0];
        std::string found = ResolvePath("modloader");
        if (!found.empty() && !(found.size() == 1 && found[0] == '/'))
            iniRoot = found[0] == '/' ? found : base + "/" + found;
        settings = ReadModSettings(iniRoot + "/modloader.ini");
    }

    struct FoundFile { std::string root; std::string path; };
    std::vector<FoundFile> collected;
    for (size_t r = 0; r < roots.size(); r++) {
        std::vector<std::string> filesInRoot;
        CollectFiles(roots[r], filesInRoot);
        for (size_t i = 0; i < filesInRoot.size(); i++) {
            FoundFile ff; ff.root = roots[r]; ff.path = filesInRoot[i];
            collected.push_back(ff);
        }
    }
    // for modloader.ini naming/rel paths we use each file's own root
    std::vector<ModFile> files;
    std::set<std::string> ignoredNames;
    for (size_t i = 0; i < collected.size(); i++) {
        std::string rel = collected[i].path.substr(collected[i].root.size() + 1);
        if (LowerText(rel) == "modloader.ini")
            continue;
        std::string mod = ModNameOf(rel);
        if (settings.ignored.count(mod)) {
            ignoredNames.insert(mod);
            continue;
        }
        ModFile file;
        std::map<std::string, int>::const_iterator priority = settings.priority.find(mod);
        file.priority = priority != settings.priority.end() ? priority->second : 0;
        file.path = collected[i].path;
        files.push_back(file);
    }
    std::sort(files.begin(), files.end(), ModFileBefore);

    if (!ignoredNames.empty())
        fprintf(stderr, "modloader: modloader.ini disables %d mod%s\n", (int)ignoredNames.size(),
                ignoredNames.size() == 1 ? "" : "s");

    unsigned long long signature = 1469598103934665603ULL;
    Mix(signature, "gtasa-port-modloader-1");

    int plugins = 0;
    for (size_t i = 0; i < files.size(); i++) {
        // relative path: strip whichever scanned root owns this file
        std::string rel = files[i].path;
        for (size_t r = 0; r < roots.size(); r++) {
            if (rel.size() > roots[r].size() + 1 && rel.compare(0, roots[r].size(), roots[r]) == 0 && rel[roots[r].size()] == '/') {
                rel = rel.substr(roots[r].size() + 1);
                break;
            }
        }
        std::string name = BaseName(files[i].path);
        std::string lower = Normalise(name);

        if (PluginFile(lower)) {
            plugins++;
            continue;
        }

        if (FxtFile(lower)) {
            int n = LoadFxtFile(files[i].path, mods.fxt);
            if (n > 0)
                fprintf(stderr, "modloader: fxt %s: %d entr%s\n", files[i].path.c_str(), n, n == 1 ? "y" : "ies");
            else
                fprintf(stderr, "modloader: fxt %s: no readable entries\n", files[i].path.c_str());
            continue;
        }

        std::string gamePath = GamePathOf(rel);
        if (gamePath.empty()) {
            // a mod's own layout isn't the game's: a data file at the mod's
            // root is the game's data file, which PC modloader also accepts
            std::string dataPath = "data/" + lower;
            if (MergeableFile(dataPath))
                gamePath = dataPath;
        }
        if (!gamePath.empty()) {
            mods.byPath[gamePath] = files[i].path;
            if (MergeableFile(gamePath))
                mods.merge[gamePath].push_back(files[i].path);
        }
        // a mod's own layout isn't the game's: match the file name too, as PC
        // modloader does for the folders that don't mirror the game's
        mods.byBase[lower] = files[i].path;
        if (Packable(lower, files[i].path))
            mods.models[lower] = files[i].path;

        struct stat info;
        if (stat(files[i].path.c_str(), &info) == 0) {
            Mix(signature, files[i].path);
            Mix(signature, (unsigned long long)info.st_size);
            Mix(signature, (unsigned long long)info.st_mtime);
        }
    }

    char stamp[64];
    snprintf(stamp, sizeof(stamp), "%016llx", signature);
    std::string signatureText(stamp);

    std::string modelsFolder = ResolvePath("models");
    if (modelsFolder.empty() || modelsFolder == "models")
        modelsFolder = base + "/models";
    else if (modelsFolder[0] != '/')
        modelsFolder = base + "/" + modelsFolder;
    std::string primary = modelsFolder + "/modloader.img";

    // data files a mod ships only lines of: merge them into the game's file and
    // hand the game the merged copy (PC modloader's std.data)
    int merged = 0;
    if (!mods.merge.empty()) {
        std::string dataFolder = modelsFolder + "/modloader_data";
        for (std::map<std::string, std::vector<std::string> >::iterator it = mods.merge.begin();
             it != mods.merge.end(); ++it) {
            std::string path;
            if (MergeDataFile(base, it->first, it->second, dataFolder, path)) {
                mods.byPath[it->first] = path;
                merged++;
            } else {
                // no mod line differed: the game's own file is already right,
                // and a partial mod file must not replace it
                mods.byPath.erase(it->first);
            }
        }
    }

    if (mods.models.empty()) {
        // a previous start's image must not keep loading mods the player removed
        RemoveOldImage(primary);
        mods.ready = true;
        if (!files.empty())
            fprintf(stderr, "modloader: %d files, %d data file%s merged, no models to pack\n",
                    (int)files.size(), merged, merged == 1 ? "" : "s");
        if (plugins > 0)
            fprintf(stderr, "modloader: %d PC .asi/CLEO plugin%s skipped (x86 Windows code cannot run on arm64)\n",
                    plugins, plugins == 1 ? "" : "s");
        return;
    }

    // The image is registered as "MODELS\\MODLOADER.IMG": CStreamingFile's name
    // holds 40 characters, so it has to live in the game's folder, relative (an
    // absolute path in the user folder would overflow it).
    if (StampMatches(primary, signatureText)) {
        mods.image = "MODELS\\MODLOADER.IMG";
    } else if (WriteImage(primary, mods.models)) {
        mods.image = "MODELS\\MODLOADER.IMG";
        if (!WriteStamp(primary, signatureText))
            fprintf(stderr, "modloader: cannot write %s.stamp: the image is made again next start\n", primary.c_str());
    } else {
        fprintf(stderr, "modloader: cannot write %s: loose models are not loaded\n", primary.c_str());
    }

    mods.ready = true;
    fprintf(stderr, "modloader: %d files, %d models, %d data file%s merged, %d fxt text%s%s%s\n", (int)files.size(),
            (int)mods.models.size(), merged, merged == 1 ? "" : "s", (int)mods.fxt.size(),
            mods.fxt.size() == 1 ? "" : "s",
            mods.image.empty() ? "" : ", image ", mods.image.empty() ? "" : mods.image.c_str());
    if (plugins > 0)
        fprintf(stderr, "modloader: %d PC .asi/CLEO plugin%s skipped (x86 Windows code cannot run on arm64)\n", plugins,
                plugins == 1 ? "" : "s");
}

extern "C" const char *PortModLoaderImageName()
{
    Mods &mods = TheMods();
    return mods.ready && !mods.image.empty() ? mods.image.c_str() : NULL;
}

extern "C" const char *PortModLoaderFxt(const char *key)
{
    Mods &mods = TheMods();
    if (!mods.ready || !key || !*key)
        return NULL;
    std::map<std::string, std::string>::const_iterator it = mods.fxt.find(LowerText(key));
    if (it == mods.fxt.end())
        return NULL;
    return it->second.c_str();
}

const char *PortModLoaderFile(const char *path)
{
    Mods &mods = TheMods();
    if (!mods.ready || !path || !*path)
        return NULL;

    std::string key = Normalise(path);
    if (key.size() >= 10 && key.compare(0, 10, "modloader/") == 0)
        return NULL;
    // the image the scan itself writes is never a mod's replacement
    if (key == "models/modloader.img")
        return NULL;
    if (key.compare(0, 21, "models/modloader_data") == 0)
        return NULL;
    if (!mods.image.empty() && key == Normalise(mods.image))
        return NULL;

    // a merged data file: only the merged copy, never a mod's partial file
    if (MergeableFile(key)) {
        std::map<std::string, std::string>::const_iterator merged = mods.byPath.find(key);
        return merged != mods.byPath.end() ? merged->second.c_str() : NULL;
    }

    std::map<std::string, std::string>::const_iterator it = mods.byPath.find(key);
    if (it != mods.byPath.end())
        return it->second.c_str();

    std::string name = BaseName(key);
    it = mods.byBase.find(name);
    if (it != mods.byBase.end())
        return it->second.c_str();
    return NULL;
}
