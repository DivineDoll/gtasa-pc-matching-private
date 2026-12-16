// See limits.h.
#include "limits.h"

#include "platform.h"

#include "Core/Pools.h"
#include "Renderer/Streaming.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>

// the compat header renames these to the port's own; this file is not the game
#undef fopen
#undef fclose
#undef fgets

namespace {

int gPedPool = NUM_PEDS;
int gVehiclePool = NUM_VEHICLES;
int gObjectPool = NUM_OBJECTS;
unsigned int gStreamingMemory;  // bytes; 0 keeps the game's value
bool gReadAny;

void Log(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    fputs("[limits] ", stderr);
    vfprintf(stderr, format, args);
    fputc('\n', stderr);
    va_end(args);
}

std::string NormaliseKey(const char *key)
{
    std::string out;
    for (const char *p = key; *p; p++)
    {
        unsigned char c = (unsigned char)*p;
        if (c == ' ' || c == '\t' || c == '_' || c == '-')
            continue;
        out.push_back((char)tolower(c));
    }
    return out;
}

bool ParseInt(const char *text, int *out)
{
    while (*text == ' ' || *text == '\t')
        text++;
    char *end = NULL;
    long value = strtol(text, &end, 0);
    if (end == text)
        return false;
    while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n')
        end++;
    if (*end && *end != ';' && *end != '#')
        return false;
    *out = (int)value;
    return true;
}

int Clamp(int value, int low, int high)
{
    if (value < low)
        return low;
    if (value > high)
        return high;
    return value;
}

void ApplyKey(const std::string &key, const char *value)
{
    int number = 0;
    if (!ParseInt(value, &number))
    {
        Log("%s: value '%s' is not a number; ignored", key.c_str(), value);
        return;
    }

    if (key == "pedpool" || key == "peds" || key == "maxpeds")
    {
        int wanted = Clamp(number, NUM_PEDS, NUM_PEDS_MAX);
        if (wanted != number)
            Log("PedPool %d is outside %d..%d, using %d", number, NUM_PEDS, NUM_PEDS_MAX, wanted);
        gPedPool = wanted;
    }
    else if (key == "vehiclepool" || key == "vehicles" || key == "maxvehicles")
    {
        int wanted = Clamp(number, NUM_VEHICLES, NUM_VEHICLES_MAX);
        if (wanted != number)
            Log("VehiclePool %d is outside %d..%d, using %d", number, NUM_VEHICLES, NUM_VEHICLES_MAX, wanted);
        gVehiclePool = wanted;
    }
    else if (key == "objectpool" || key == "objects" || key == "maxobjects")
    {
        int wanted = Clamp(number, NUM_OBJECTS, NUM_OBJECTS_MAX);
        if (wanted != number)
            Log("ObjectPool %d is outside %d..%d, using %d", number, NUM_OBJECTS, NUM_OBJECTS_MAX, wanted);
        gObjectPool = wanted;
    }
    else if (key == "streamingmemory" || key == "streamingmemorymb" || key == "memory")
    {
        int wanted = Clamp(number, 24, 512);
        if (wanted != number)
            Log("StreamingMemory %d MB is outside 24..512, using %d", number, wanted);
        gStreamingMemory = (unsigned int)wanted * 1024u * 1024u;
    }
    else if (key == "modelids" || key == "vehicleids" || key == "pedids" || key == "objectids" ||
             key == "idlimit" || key == "imglistsize" || key == "colmodelimit")
    {
        Log("%s is not supported by this experimental subset; ignored", key.c_str());
    }
    else
    {
        Log("unknown key '%s'; ignored", key.c_str());
    }
}

void ReadFile(const char *name)
{
    std::string path = ResolvePath(name);
    FILE *file = fopen(path.c_str(), "r");
    if (!file)
        return;

    Log("reading %s", path.c_str());
    gReadAny = true;

    char line[1024];
    while (fgets(line, sizeof(line), file))
    {
        char *comment = strpbrk(line, ";#");
        if (comment)
            *comment = 0;

        char *start = line;
        while (*start == ' ' || *start == '\t')
            start++;
        char *equals = strchr(start, '=');
        if (!equals)
            continue;
        *equals = 0;

        char *end = equals - 1;
        while (end >= start && (*end == ' ' || *end == '\t'))
            *end-- = 0;

        std::string key = NormaliseKey(start);
        if (key.empty())
            continue;

        char *value = equals + 1;
        while (*value == ' ' || *value == '\t')
            value++;
        size_t length = strlen(value);
        while (length > 0 && (value[length - 1] == '\r' || value[length - 1] == '\n'))
            value[--length] = 0;

        ApplyKey(key, value);
    }
    fclose(file);
}

}  // namespace

extern "C" int PortLimitPedPool(void)
{
    return gPedPool;
}

extern "C" int PortLimitVehiclePool(void)
{
    return gVehiclePool;
}

extern "C" int PortLimitObjectPool(void)
{
    return gObjectPool;
}

extern "C" unsigned int PortLimitStreamingMemory(void)
{
    return gStreamingMemory;
}

void PortLimitsInitialise()
{
    ReadFile("limit_adjuster.ini");
    ReadFile("modloader/limit_adjuster.ini");

    if (gStreamingMemory)
        CStreaming::ms_memoryAvailable = gStreamingMemory;

    if (!gReadAny)
        Log("no limit_adjuster.ini; the game's own limits are unchanged");
    else
        Log("pools: peds %d, vehicles %d, objects %d; streaming %u MB", gPedPool, gVehiclePool, gObjectPool,
            gStreamingMemory ? gStreamingMemory / (1024u * 1024u) : CStreaming::ms_memoryAvailable / (1024u * 1024u));
}
