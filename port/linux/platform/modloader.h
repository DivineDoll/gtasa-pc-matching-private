// The player's mods: a "modloader" folder in the game's folder, laid out as PC
// modloader's mods are (one folder per mod, files mirroring the game's folders
// or loose models). The port reads the folder once, before the game opens
// anything, and turns it into things the game already understands:
//
//  - a file the game opens by name (data/handling.cfg, data/gta.dat, an .ide,
//    a .ipl, a sound bank, ...) is opened from the mod instead;
//  - the flat data files (gta.dat, handling.cfg, weapon.dat, ...) are merged
//    line by line into the game's own file, as PC modloader's std.data does,
//    so a mod can ship only the lines it changes;
//  - the loose .dff/.txd/.col/.ipl/.ifp/.rrr files are packed into
//    models/modloader.img, which CStreaming reads before gta3.img, so a model
//    or texture with the same name as the game's wins;
//  - an .img a mod ships (including a replacement gta3.img) is opened instead
//    of the game's, which is how PC modloader's std.img handles archives.
//
// A PC mod that only replaces files (models, textures, data lines) works this
// way. A mod that needs a PC .asi or CLEO plugin does not: those are x86
// Windows code, and are reported and skipped.
//
// The scan and the archive are made by platform/modloader.cpp (port/linux, the
// Android build uses the same layer). Nothing is read from the folder again, so
// a mod dropped in while the game runs is seen at the next start.
#pragma once

// Scans <working folder>/modloader and writes models/modloader.img if the mods
// have models. Called once, after PortSelectDataDirectory (the working folder
// is the game's) and before the game reads any file. Logs what it found. Safe
// to call when there is no modloader folder: it does nothing then.
void PortModLoaderInitialise();

// The image to register with CStreaming before gta3.img, or NULL when no mod
// has a model: "MODELS\\MODLOADER.IMG", read from the game's own models folder.
extern "C" const char *PortModLoaderImageName();

// The mod file to open instead of the game's path, or NULL when the mods don't
// replace it. Only for read-only opens: a save or a setting is never diverted.
// Called by the platform's fopen and CreateFileA (win32.cpp).
const char *PortModLoaderFile(const char *path);

// A text override from a mod's .fxt file (KEY<TAB>text), or NULL when no mod
// defines the key. The key is matched case-insensitively. The returned pointer
// stays valid for the life of the game. Called by CText::Get (GTA_PORT).
extern "C" const char *PortModLoaderFxt(const char *key);
