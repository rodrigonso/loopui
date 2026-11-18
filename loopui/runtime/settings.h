#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/schar.h"

namespace Json
{
    struct Value;
}

// Settings: what an app keeps between runs, in config.json in its data directory. Each part of
// the app registers a section, an object under its own name, with a Load callback that reads it
// and a Save callback that writes it.
//
//   Runtime::Settings::RegisterSection({ S("notes"), LoadNotes, SaveNotes, &g_notes });
//   ...
//   Runtime::Settings::Save(); // after a change; it writes every section
//
// The file is read once, when the app starts. A file that can't be read (not JSON, not an
// object, or over 16 MB) is moved to config.unreadable.json and the app starts from defaults, so
// a save never replaces what the user had. A save writes back, as they were read, the sections
// in the file that nothing registered this run.
namespace Runtime::Settings
{
    // section is null when the file has no such section; keep the defaults then.
    using LoadSectionFn = void (*)(const Json::Value* section, void* userData);
    using SaveSectionFn = Json::Value (*)(SArena* arena, void* userData);

    struct Section
    {
        const SChar* Name;
        LoadSectionFn Load;
        SaveSectionFn Save;
        void* UserData;
    };

    void RequestSaveAfterInitialization();

    // Registers the section and loads it from the file: Load runs before this returns. Saves
    // are held off while it runs. A section registered again under the same name replaces the
    // first, and loads again. At most 16 sections.
    void RegisterSection(const Section& section);
    // Runs the section's Load again, from the file as it was read at startup. RegisterSection
    // already loads, so this is needed only to undo changes not yet saved.
    void LoadRegisteredSection(const SChar* name);
    // Writes the whole file now, on the calling thread, replacing it atomically.
    void Save();

    void SetAppData(void* data);
    void* GetAppDataRaw();
    template <typename T> T* GetAppData() { return static_cast<T*>(GetAppDataRaw()); }

    // A context owns one settings file and binds it while current.
    namespace Internal
    {
        struct State;
        // Loads config.json from appDataDirectory. Null keeps settings in memory only.
        State* Create(SArena* permanentArena, const SChar* appDataDirectory);
        void Bind(State* settings);
        // Writes the repairs requested while the app initialized, once.
        void CompleteInitialization();
    }
}
