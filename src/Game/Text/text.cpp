#include "text.h"
#include "messages.h"
#include "../Core/FileMgr.h"
#include "../Core/Game.h"
#include "../Core/KeyGen.h"
#include "../Core/Timer.h"
#include "../FrontEnd/Frontend.h"
#include <new>
#include <stdio.h>
#include <string.h>
// the original's file works out Camera.h and handlingMgr.h's constants at startup (8533a0-853440, #383)
#include "../Core/Camera.h"
#include "../Vehicles/handlingMgr.h"

#if defined(GTA_PORT)
extern "C" const char *PortModLoaderFxt(const char *key);
#endif

// Android's, in its order
CText TheText;
char gGxtString[GXT_STRING_LENGTH];
char gGxtString2[GXT_STRING_LENGTH];
char GxtErrorString[GXT_ERROR_STRING_LENGTH];

// The numbers left bare in this file (#4452): the upper-case tables cover the characters 128 to 255 (hence `C - 128`),
// GxtCharToAscii's runs map the GXT font's accented letters back to Latin-1, and the Filename and CheckName buffers
// are sized for the GXT file names and a mission's 8-character table name; Android's text.cpp has the same literals

// libGTASA's order (DWARF: UpperCaseTable 521, FrenchUpperCaseTable 531), which the original's .data has too (8d3038,
// 8d30b8); Android's text has them the other way round
static unsigned char UpperCaseTable[128] = {
    128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149,
    150, 128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148,
    149, 173, 173, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189, 190, 191, 192, 193,
    194, 195, 196, 197, 198, 199, 200, 201, 202, 203, 204, 205, 206, 207, 208, 209, 210, 211, 212, 213, 214, 215,
    216, 217, 218, 219, 220, 221, 222, 223, 224, 225, 226, 227, 228, 229, 230, 231, 232, 233, 234, 235, 236, 237,
    238, 239, 240, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255,
};

static unsigned char FrenchUpperCaseTable[128] = {
    128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149,
    150, 65,  65,  65,  65,  132, 133, 69,  69,  69,  69,  73,  73,  73,  73,  79,  79,  79,  79,  85,  85,  85,
    85,  173, 173, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189, 190, 191, 192, 193,
    194, 195, 196, 197, 198, 199, 200, 201, 202, 203, 204, 205, 206, 207, 208, 209, 210, 211, 212, 213, 214, 215,
    216, 217, 218, 219, 220, 221, 222, 223, 224, 225, 226, 227, 228, 229, 230, 231, 232, 233, 234, 235, 236, 237,
    238, 239, 240, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255,
};

bool8 CKeyArray::Load(const UInt32 Bytes, s_native FileId, UInt32 *pNumCharsRead, bool8 LoadFromMemoryCard)
{
    Int32 C;
    Int32 SizeRead;
    Char CharacterFromFile;

#if !defined(GTA_PORT)
    Count = Bytes / sizeof(CKeyEntry);

    pBuffer = new CKeyEntry[Count];

    for (C = 0; C < Bytes; C++)
    {
        if (!LoadFromMemoryCard)
            SizeRead = CFileMgr::Read(FileId, &CharacterFromFile, 1);

        if (SizeRead != 1)
            return false;

        ((char *)pBuffer)[C] = CharacterFromFile;
        (*pNumCharsRead)++;
    }
#else
    // the ports' (#4421): the file's entries are PC's 8 bytes, a 32-bit offset and the key, where CKeyEntry is wider;
    // read as such and widened entry by entry, as Android's arm64 build does
    UInt32 Entry[2];

    Count = Bytes / sizeof(Entry);

    pBuffer = new CKeyEntry[Count];

    for (C = 0; C < Count; C++)
    {
        if (CFileMgr::Read(FileId, (char *)Entry, sizeof(Entry)) != sizeof(Entry))
            return false;

        pBuffer[C].pData = (char *)(u_native)Entry[0];
        pBuffer[C].TextHashKey = Entry[1];
        *pNumCharsRead += sizeof(Entry);
    }
#endif

    return true;
}

void CKeyArray::Unload()
{
    if (pBuffer)
    {
        delete[] pBuffer;
        pBuffer = NULL;
    }

    Count = 0;
}

void CKeyArray::Update(char *pDataBuffer)
{
    UInt32 I = 0;

    CKeyEntry *p;
    for (p = pBuffer; I < Count; I++, p++)
    {
        p->pData = (char *)((u_native)p->pData + (u_native)pDataBuffer);
    }
}

char *CKeyArray::Search(const Char *pSearchKey, Bool8 *bFoundTheText)
{
    UInt32 hash_key = CKeyGen::GetUppercaseKey(pSearchKey);
    CKeyEntry *pFound = BinarySearch(hash_key, pBuffer, 0, Count - 1);

    if (pFound == NULL)
    {
        *bFoundTheText = false;
        return NULL;
    }

    *bFoundTheText = true;
    return pFound->pData;
}

CKeyEntry *CKeyArray::BinarySearch(const UInt32 hash_key, CKeyEntry *pBuffer, Int16 StartIndex, Int16 EndIndex)
{
    UInt16 MiddleIndex;

    while (StartIndex <= EndIndex)
    {
        MiddleIndex = (StartIndex + EndIndex) / 2;

        if (pBuffer[MiddleIndex].TextHashKey == hash_key)
        {
            return &pBuffer[MiddleIndex];
        }
        else if (hash_key <= pBuffer[MiddleIndex].TextHashKey)
        {
            EndIndex = MiddleIndex - 1;
        }
        else
        {
            StartIndex = MiddleIndex + 1;
        }
    }

    return NULL;
}

bool8 CData::Load(const UInt32 Bytes, s_native FileId, UInt32 *pNumCharsRead, bool8 LoadFromMemoryCard)
{
    Int32 C;
    Int32 SizeRead;
    Char CharacterFromFile;

    Count = Bytes;

    pBuffer = new char[Bytes];

    for (C = 0; C < Bytes; C++)
    {
        if (!LoadFromMemoryCard)
            SizeRead = CFileMgr::Read(FileId, &CharacterFromFile, 1);

        if (SizeRead != 1)
            return false;

        pBuffer[C] = CharacterFromFile;
        (*pNumCharsRead)++;
    }

    return true;
}

void CData::Unload()
{
    if (pBuffer)
    {
        delete[] pBuffer;
        pBuffer = NULL;
    }

    Count = 0;
}

// libGTASA's DWARF declares these locals at function scope (467-471); mobile reads the table in one call, so the
// per-byte loop below is PC's. Its counter, character and value are the DWARF's loop2, CharacterFromFile and
// check_value, which their types pick out one to one; UInt32AsCharacters and SizeRead are unused here
void CMissionTextOffsets::Load(const UInt32 Bytes, s_native FileId, UInt32 *pNumCharsRead, int32 ActualFileSize)
{
    UInt16 loop, loop2;
    UInt32 NumOfEntries, check_value;
    UInt8 UInt32AsCharacters[4];
    Int32 SizeRead;
    Char CharacterFromFile;

    NumOfEntries = Bytes / sizeof(MissionTextOffset);

    for (loop = 0; loop < NumOfEntries; loop++)
    {
        MissionTextOffset *pEntry = &OffsetEntries[loop];
        char *pDest = pEntry->KeyStem;
        for (loop2 = 0; loop2 < MISSION_TEXT_NAME_LENGTH; loop2++)
        {
            CFileMgr::Read(FileId, &CharacterFromFile, 1);
            *pDest = CharacterFromFile;
            (*pNumCharsRead)++;
            pDest++;
        }

        pDest = (char *)&check_value;
        for (loop2 = 0; loop2 < 4; loop2++)  // check_value's 4 bytes
        {
            CFileMgr::Read(FileId, pDest, 1);
            (*pNumCharsRead)++;
            pDest++;
        }

        pEntry->Offset = check_value;
    }

    NumberOfEntries = NumOfEntries;
}

char CText::GetUpperCase(const char C)
{
    switch (LanguageCode)
    {
    case 'e':
        if (C >= 'a' && C <= 'z')
            return C - ('a' - 'A');
        break;
    case 'f':
        if (C >= 'a' && C <= 'z')
            return C - ('a' - 'A');
        if (C >= 128 && C <= 255)
            return FrenchUpperCaseTable[C - 128];
        break;
    case 'g':
    case 'i':
    case 's':
        if (C >= 'a' && C <= 'z')
            return C - ('a' - 'A');
        if (C >= 128 && C <= 255)
            return UpperCaseTable[C - 128];
        break;
    }

    return C;
}

char *GxtCharToAscii(char *pInString, UInt8 amount_to_shift)
{
    char *pU = pInString;
    static char aStr[GXT_ASCII_STRING_LENGTH];
    Int32 I = 0;

    if (amount_to_shift > 0)
        pU += amount_to_shift;

    while (pU && I < GXT_ASCII_STRING_LENGTH - 1 && *pU != 0)
    {
        // the GXT font's accented letters (0x80-0xcf) back to their Latin-1 codes, a run at a time; '#' for the rest
        if (*pU >= 0x80)
        {
            if (*pU <= 0x83)
                aStr[I] = *pU + 0x40;
            else if (*pU >= 0x84 && *pU <= 0x8d)
                aStr[I] = *pU + 0x42;
            else if (*pU >= 0x8e && *pU <= 0x91)
                aStr[I] = *pU + 0x44;
            else if (*pU >= 0x92 && *pU <= 0x95)
                aStr[I] = *pU + 0x47;
            else if (*pU >= 0x96 && *pU <= 0x9a)
                aStr[I] = *pU + 0x49;
            else if (*pU >= 0x9b && *pU <= 0xa4)
                aStr[I] = *pU + 0x4b;
            else if (*pU >= 0xa5 && *pU <= 0xa8)
                aStr[I] = *pU + 0x4d;
            else if (*pU >= 0xa9 && *pU <= 0xcc)
                aStr[I] = *pU + 0x50;
            else if (*pU == 0xcd)
                aStr[I] = 0xd1;  // Ñ
            else if (*pU == 0xce)
                aStr[I] = 0xf1;  // ñ
            else if (*pU == 0xcf)
                aStr[I] = 0xbf;  // ¿
            else
                aStr[I] = '#';
        }
        else
            aStr[I] = *pU;

        pU++;
        I++;
    }

    aStr[I] = 0;
    return aStr;
}

char *GxtCharToAsciiForSaveLoad(char *pInString)
{
    char *pU = pInString;
    static char aStr[GXT_ASCII_STRING_LENGTH];
    Int32 I = 0;

    while (pU && I <= GXT_ASCII_STRING_LENGTH - 1 && *pU != 0)
    {
        if (*pU >= 127 || *pU == '/' || *pU == '*' || *pU == '?')  // DEL and above, and what a file name can't hold
            aStr[I] = ' ';
        else
            aStr[I] = *pU;

        pU++;
        I++;
    }

    aStr[I] = 0;
    return aStr;
}

void TextCopy(char *pOutStr, const char *pInStr)
{
    while (*pInStr)
    {
        *pOutStr = *pInStr;
        pInStr++;
        pOutStr++;
    }

    *pOutStr = 0;
}

bool8 CText::ReadChunkHeader(ChunkHeader *pHead, s_native FileId, UInt32 *pNumCharsRead, bool8 LoadFromMemoryCard)
{
    Char CharacterFromFile;
    UInt16 loop;
    Int32 SizeRead;

    for (loop = 0; loop < sizeof(ChunkHeader); loop++)
    {
        if (!LoadFromMemoryCard)
            SizeRead = CFileMgr::Read(FileId, &CharacterFromFile, 1);

        if (SizeRead != 1)
            return false;

        ((char *)pHead)[loop] = CharacterFromFile;
        (*pNumCharsRead)++;
    }

    return true;
}

void CText::Load(bool8 bKeepMissionText)
{
    ChunkHeader Head;
    Char Filename[18];
    Bool8 bReadKeyChunk, bReadTextChunk;
    UInt16 IgnoreLoop;
    UInt32 NumOfCharactersRead;
    Char CharacterFromFile;
    UInt16 TempUInt16;

    bReadKeyChunk = false;
    bReadTextChunk = false;
    bUsesMultipleTextChunks = false;

    Unload(bKeepMissionText);

    CFileMgr::SetDir("TEXT");

    switch (FrontEndMenuManager.m_PrefsLanguage)
    {
    case LANGUAGE_ENGLISH:
        sprintf(Filename, "AMERICAN.GXT");
        break;
    case LANGUAGE_FRENCH:
        sprintf(Filename, "FRENCH.GXT");
        break;
    case LANGUAGE_GERMAN:
        sprintf(Filename, "GERMAN.GXT");
        break;
    case LANGUAGE_ITALIAN:
        sprintf(Filename, "ITALIAN.GXT");
        break;
    case LANGUAGE_SPANISH:
        sprintf(Filename, "SPANISH.GXT");
        break;
    }

    s_native FileId = CFileMgr::OpenFile(Filename, "rb");

    CFileMgr::Read(FileId, (char *)&TempUInt16, sizeof(UInt16));
    CFileMgr::Read(FileId, (char *)&TempUInt16, sizeof(UInt16));

    NumOfCharactersRead = GXT_HEADER_SIZE;

    while (!bReadKeyChunk || !bReadTextChunk)
    {
        ReadChunkHeader(&Head, FileId, &NumOfCharactersRead, false);

        if (Head.Size != 0)
        {
            if (strncmp(Head.Type, "TABL", sizeof(Head.Type)) == 0)
            {
                MissionTextOffsets.Load(Head.Size, FileId, &NumOfCharactersRead, GXT_MAIN_FILE_SIZE);
                bUsesMultipleTextChunks = true;
            }
            else if (strncmp(Head.Type, "TKEY", sizeof(Head.Type)) == 0)
            {
                KeyArray.Load(Head.Size, FileId, &NumOfCharactersRead, false);
                bReadKeyChunk = true;
            }
            else if (strncmp(Head.Type, "TDAT", sizeof(Head.Type)) == 0)
            {
                Data.Load(Head.Size, FileId, &NumOfCharactersRead, false);
                bReadTextChunk = true;
            }
            else
            {
                for (IgnoreLoop = 0; IgnoreLoop < Head.Size; IgnoreLoop++)
                {
                    CFileMgr::Read(FileId, &CharacterFromFile, 1);
                    NumOfCharactersRead++;
                }
            }
        }
    }

    KeyArray.Update(Data.pBuffer);

    CFileMgr::CloseFile(FileId);

    strcpy(LoadedCDErrorText, GxtCharToAscii(TheText.Get("CDERROR"), 0));
    bTextIsLoaded = true;

    CFileMgr::SetDir("");

    if (!bKeepMissionText && CGame::bMissionPackGame)
    {
        while (!bMissionTextIsLoaded && CGame::bMissionPackGame > 0)
        {
            if (FrontEndMenuManager.CheckMissionPackValidMenu())
            {
                CTimer::Suspend();
                LoadMissionPackText();
                CFileMgr::SetDir("");
                CTimer::Resume();
            }
        }
    }
}

void CText::LoadMissionPackText()
{
    // Found, MissionTextIndexToLoad and ReadTextDataFromMemoryCard are unused: libGTASA's DWARF (1249, 1252, 1257;
    // const 0, -1, 0)
    ChunkHeader Head;
    Bool8 Found = FALSE;
    Bool8 bReadKeyChunk, bReadTextChunk;
    Char Filename[50];
    Int16 MissionTextIndexToLoad = -1;
    UInt16 IgnoreLoop;
    UInt32 NumOfCharactersRead;
    Char CharacterFromFile;
    bool ReadTextDataFromMemoryCard = false;
    UInt16 TempUInt16;

    CMessages::ClearAllMessagesDisplayedByGame(true);

    CFileMgr::SetDir("");

    MissionTextKeyArray.Unload();
    MissionTextData.Unload();

    bMissionTextIsLoaded = false;
    bReadKeyChunk = false;
    bReadTextChunk = false;
    memset(LoadedMissionTextName, 0, sizeof(LoadedMissionTextName));

    CFileMgr::SetDirMyDocuments();
    sprintf(Filename, "MPACK//MPACK%d//TEXT.GXT", CGame::bMissionPackGame);
    s_native FileId = CFileMgr::OpenFile(Filename, "rb");

    if (FileId <= 0)
    {
        bMissionTextIsLoaded = false;
        return;
    }

    if (CFileMgr::Read(FileId, (char *)&TempUInt16, sizeof(UInt16)) != sizeof(UInt16))
    {
        bMissionTextIsLoaded = false;
        return;
    }

    if (CFileMgr::Read(FileId, (char *)&TempUInt16, sizeof(UInt16)) != sizeof(UInt16))
    {
        bMissionTextIsLoaded = false;
        return;
    }

    NumOfCharactersRead = GXT_HEADER_SIZE;

    while (!bReadKeyChunk || !bReadTextChunk)
    {
        if (!ReadChunkHeader(&Head, FileId, &NumOfCharactersRead, false))
        {
            bMissionTextIsLoaded = false;
            return;
        }

        if (Head.Size != 0)
        {
            if (strncmp(Head.Type, "TKEY", sizeof(Head.Type)) == 0)
            {
                MissionTextKeyArray.Load(Head.Size, FileId, &NumOfCharactersRead, false);
                bReadKeyChunk = true;
            }
            else if (strncmp(Head.Type, "TDAT", sizeof(Head.Type)) == 0)
            {
                MissionTextData.Load(Head.Size, FileId, &NumOfCharactersRead, false);
                bReadTextChunk = true;
            }
            else
            {
                for (IgnoreLoop = 0; IgnoreLoop < Head.Size; IgnoreLoop++)
                {
                    if (CFileMgr::Read(FileId, &CharacterFromFile, 1) != 1)
                    {
                        bMissionTextIsLoaded = false;
                        return;
                    }
                    NumOfCharactersRead++;
                }
            }
        }
    }

    MissionTextKeyArray.Update(MissionTextData.pBuffer);

    strcpy(LoadedMissionTextName, "MPNAME");

    bMissionTextIsLoaded = true;
}

void CText::GetNameOfLoadedMissionText(char *pStringToFill)
{
    strcpy(pStringToFill, LoadedMissionTextName);
}

void CText::LoadMissionText(char *pMissionTextStem)
{
    if (CGame::bMissionPackGame)
        return;

    ChunkHeader Head;
    UInt16 loop;
    Bool8 Found;
    Bool8 bReadKeyChunk, bReadTextChunk;
    Char Filename[18];
    UInt16 string_length1, string_length2;
    Int16 MissionTextIndexToLoad;
    UInt16 IgnoreLoop;
    UInt32 NumOfCharactersRead;
    Int32 SizeRead;
    Char CharacterFromFile;
    Char CheckName[10];

    CMessages::ClearAllMessagesDisplayedByGame(true);

    MissionTextKeyArray.Unload();
    MissionTextData.Unload();

    bMissionTextIsLoaded = false;
    bReadKeyChunk = false;
    bReadTextChunk = false;
    for (loop = 0; loop < MISSION_TEXT_NAME_LENGTH; loop++)
        LoadedMissionTextName[loop] = 0;

    Found = false;
    loop = 0;
    string_length1 = strlen(pMissionTextStem);
    while (loop < MissionTextOffsets.NumberOfEntries && Found == false)
    {
        string_length2 = strlen(MissionTextOffsets.OffsetEntries[loop].KeyStem);
        if (string_length1 == string_length2 &&
            strncmp(MissionTextOffsets.OffsetEntries[loop].KeyStem, pMissionTextStem, string_length1) == 0)
        {
            Found = true;
        }
        else
        {
            loop++;
        }
    }

    if (Found)
    {
        CFileMgr::SetDir("TEXT");

        switch (FrontEndMenuManager.m_PrefsLanguage)
        {
        case LANGUAGE_ENGLISH:
            sprintf(Filename, "AMERICAN.GXT");
            break;
        case LANGUAGE_FRENCH:
            sprintf(Filename, "FRENCH.GXT");
            break;
        case LANGUAGE_GERMAN:
            sprintf(Filename, "GERMAN.GXT");
            break;
        case LANGUAGE_ITALIAN:
            sprintf(Filename, "ITALIAN.GXT");
            break;
        case LANGUAGE_SPANISH:
            sprintf(Filename, "SPANISH.GXT");
            break;
        }

        MissionTextIndexToLoad = loop;

        Int32 SeekPosition;

        CTimer::Suspend();

        SeekPosition = MissionTextOffsets.OffsetEntries[MissionTextIndexToLoad].Offset;

        s_native FileId = CFileMgr::OpenFile(Filename, "rb");

        CFileMgr::Seek(FileId, SeekPosition, 0);

        NumOfCharactersRead = 0;

        for (IgnoreLoop = 0; IgnoreLoop < MISSION_TEXT_NAME_LENGTH; IgnoreLoop++)
        {
            CFileMgr::Read(FileId, &CheckName[IgnoreLoop], 1);
            NumOfCharactersRead++;
        }

        strncmp(CheckName, pMissionTextStem, MISSION_TEXT_NAME_LENGTH);

        while (!bReadKeyChunk || !bReadTextChunk)
        {
            ReadChunkHeader(&Head, FileId, &NumOfCharactersRead, false);

            if (Head.Size != 0)
            {
                if (strncmp(Head.Type, "TKEY", sizeof(Head.Type)) == 0)
                {
                    MissionTextKeyArray.Load(Head.Size, FileId, &NumOfCharactersRead, false);
                    bReadKeyChunk = true;
                }
                else if (strncmp(Head.Type, "TDAT", sizeof(Head.Type)) == 0)
                {
                    MissionTextData.Load(Head.Size, FileId, &NumOfCharactersRead, false);
                    bReadTextChunk = true;
                }
                else
                {
                    for (IgnoreLoop = 0; IgnoreLoop < Head.Size; IgnoreLoop++)
                    {
                        CFileMgr::Read(FileId, &CharacterFromFile, 1);
                        NumOfCharactersRead++;
                    }
                }
            }
        }

        MissionTextKeyArray.Update(MissionTextData.pBuffer);

        CFileMgr::CloseFile(FileId);
        CTimer::Resume();
        CFileMgr::SetDir("");

        strcpy(LoadedMissionTextName, pMissionTextStem);

        bMissionTextIsLoaded = true;
    }
}

void CText::Unload(bool8 bKeepMissionText)
{
    UInt16 loop;
    CMessages::ClearAllMessagesDisplayedByGame(false);

    KeyArray.Unload();
    Data.Unload();

    bTextIsLoaded = false;

    if (!bKeepMissionText)
    {
        MissionTextKeyArray.Unload();
        MissionTextData.Unload();

        bMissionTextIsLoaded = false;
        for (loop = 0; loop < MISSION_TEXT_NAME_LENGTH; loop++)
            LoadedMissionTextName[loop] = 0;
    }
}

char *CText::Get(const char *Ident)
{
    char *pReturnText;
    Bool8 Found = false;
    char ErrorString[GXT_ERROR_STRING_LENGTH];

    if (Ident[0] == ' ' || Ident[0] == 0)
    {
        sprintf(ErrorString, "");
        memcpy(GxtErrorString, ErrorString, sizeof(GxtErrorString));
        return GxtErrorString;
    }

#if defined(GTA_PORT)
    // Modloader FXT text override (PC CLEO/modloader-style): a mod can add or replace a
    // GXT string by key. Returned as a static buffer because CText::Get returns char*.
    {
        const char *fxt = PortModLoaderFxt(Ident);
        if (fxt) {
            static char gFxtString[GXT_STRING_LENGTH];
            strncpy(gFxtString, fxt, sizeof(gFxtString) - 1);
            gFxtString[sizeof(gFxtString) - 1] = 0;
            return gFxtString;
        }
    }
#endif

    pReturnText = KeyArray.Search(Ident, &Found);

    if (Found)
        return pReturnText;

    if ((CGame::bMissionPackGame && bMissionTextIsLoaded) || (bUsesMultipleTextChunks && bMissionTextIsLoaded))
    {
        pReturnText = MissionTextKeyArray.Search(Ident, &Found);
        if (Found)
            return pReturnText;
    }

    sprintf(ErrorString, "");
    memcpy(GxtErrorString, ErrorString, sizeof(GxtErrorString));
    return GxtErrorString;
}

CText::CText()
{
    bMissionTextIsLoaded = false;
    bUsesMultipleTextChunks = false;
    LanguageCode = 'e';
    for (UInt16 loop = 0; loop < MISSION_TEXT_NAME_LENGTH; loop++)
        LoadedMissionTextName[loop] = 0;

    for (Int32 i = 0; i < GXT_ERROR_STRING_LENGTH; i++)
        GxtErrorString[i] = 0;
}

CText::~CText()
{
}
