#include "loopui/pch.h"
#include "harness/cli/gallery/state.h"

namespace Harness::Cli::GalleryApp
{
    namespace
    {
        using Directory = FileSystem::Directory;
        using Kind = Desktop::MessageKind;
        using Role = Desktop::ButtonRole;

        struct Folder
        {
            Directory Key;
            const SChar* Name;
            const SChar* Path = nullptr;
        };

        struct State
        {
            UI::TextInput::State* Text = nullptr;
            SArena* Arena = nullptr;
            SArena* Selection = nullptr;
            const SChar** Paths = nullptr;
            u32 Count = 0;
            const SChar* FileStatus = S("Save as selects a destination without writing a file.");
            const SChar* MessageStatus = S("Confirmation examples do not change any files.");
            const SChar* ShellStatus = S("Select a file or folder above to open or reveal it.");
            const SChar* ClipboardStatus = S("Copy the field or replace it with clipboard text.");
            Folder Folders[10] = {
                { Directory::Home, S("Home") }, { Directory::Desktop, S("Desktop folder") },
                { Directory::Documents, S("Documents") }, { Directory::Downloads, S("Downloads") },
                { Directory::Pictures, S("Pictures") }, { Directory::Music, S("Music") },
                { Directory::Videos, S("Videos") }, { Directory::AppData, S("App data") },
                { Directory::Cache, S("Cache") }, { Directory::Temporary, S("Temporary") },
            };
        };
        State* g = nullptr;

        void Initialize(SArena* arena, GalleryHost*)
        {
            g = SArena_Push<State>(arena);
            g->Arena = arena;
        }

        void Prepare()
        {
            g->Text = UI::TextInput::MakeState();
            const SChar* sample = S("Hello from LoopUI!");
            UI::TextInput::SetText(g->Text, sample, SStr_Length(sample));
            g->Selection = SArena_Create({ .Name = "gallery selection", .Trim = SArenaTrim::Decommit });
            for (auto& folder : g->Folders) folder.Path = FileSystem::GetDirectory(g->Arena, folder.Key);
        }

        void Shutdown()
        {
            if (!g->Text) return;
            UI::TextInput::ReleaseState(g->Text);
            SArena_Release(g->Selection);
        }

        void BeginSection(const SChar* id, const SChar* title)
        {
            BeginStage(id, 0, false);
            SectionLabel(S("section"), title);
        }

        void Row() { UI::BeginContainer(S("actions"), WrapRowOptions()); }

        bool Button(const SChar* id, const SChar* label, bool disabled = false)
        {
            return UI::Button::Build(id, Label(label), UI::Button::Options{}.Disabled(disabled)).Activated();
        }

        void Note(const SChar* id, const SChar* text)
        {
            UI::Text(id, Label(text), UI::TextOptions{}.Width(UI::SizeFill()).Selectable().FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)));
        }

        const SChar* Outcome(const Desktop::Result& result)
        {
            switch (result.Outcome)
            {
            case Desktop::Status::Accepted: return S("Accepted");
            case Desktop::Status::Cancelled: return S("Cancelled");
            case Desktop::Status::Unsupported: return S("Unavailable");
            default: return S("Failed");
            }
        }

        void Selected(const Desktop::Result& result)
        {
            SArena_Reset(g->Selection);
            g->FileStatus = Outcome(result);
            g->Count = result.PathCount;
            g->Paths = SArena_PushArray<const SChar*>(g->Selection, g->Count);
            for (u32 i = 0; i < g->Count; ++i)
                g->Paths[i] = SArena_PushCopy(g->Selection, result.Paths[i], (size_t)SStr_Length(result.Paths[i]) + 1);
            g->ShellStatus = g->Count ? S("Open and reveal use the first selected path.") : S("Select a file or folder above.");
        }

        void Files()
        {
            BeginSection(S("files"), S("File dialogs"));
            Row();
            if (Button(S("open_file"), S("Open file"))) Desktop::OpenFile({}, Selected);
            if (Button(S("open_many"), S("Open multiple"))) Desktop::OpenFile({ .Multiple = true }, Selected);
            if (Button(S("open_image"), S("Choose image…")))
            {
                const SChar* extensions[] = { S("png"), S("jpg"), S("jpeg"), S("webp") };
                const Desktop::FileFilter images = { S("Images"), extensions, 4 };
                Desktop::OpenFile({ .Title = S("Choose an image"), .Filters = &images, .FilterCount = 1 }, Selected);
            }
            if (Button(S("save_file"), S("Save as…"))) Desktop::SaveFile({ .SuggestedName = S("Untitled.txt"), .DefaultExtension = S("txt") }, Selected);
            if (Button(S("pick_folder"), S("Choose folder"))) Desktop::PickFolder({}, Selected);
            UI::EndContainer();
            if (!g->Count) Note(S("native_selection"), g->FileStatus);
            for (u32 i = 0; i < g->Count; ++i)
            {
                SChar id[32];
                SStr_Format(id, S("selected_%u"), i);
                Note(i ? id : S("native_selection"), g->Paths[i]);
            }
            EndStage();
        }

        void Messages()
        {
            static constexpr Desktop::MessageButton remove[] = { { S("Delete"), Role::Destructive }, { S("Cancel"), Role::Cancel } };
            static constexpr Desktop::MessageButton save[] = { { S("Save") }, { S("Discard"), Role::Destructive }, { S("Cancel"), Role::Cancel } };
            BeginSection(S("messages"), S("Native messages"));
            Row();
            auto show = [](const Desktop::MessageOptions& options)
            {
                Desktop::ShowMessage(options, [](const Desktop::Result& result)
                {
                    auto* buttons = (const Desktop::MessageButton*)result.UserData;
                    if (result.ButtonIndex == UINT32_MAX) g->MessageStatus = Outcome(result);
                    else g->MessageStatus = buttons ? buttons[result.ButtonIndex].Label : S("OK");
                }, (void*)options.Buttons);
            };
            if (Button(S("info"), S("Information"))) show({ .Message = S("Export complete"), .Detail = S("Your document is ready to share.") });
            if (Button(S("warning"), S("Warning"))) show({ .Message = S("Storage is running low"), .Kind = Kind::Warning });
            if (Button(S("error"), S("Error"))) show({ .Message = S("Could not open the document"), .Detail = S("The file was moved or renamed."), .Kind = Kind::Error });
            if (Button(S("confirm_delete"), S("Confirm deletion")))
                show({ .Message = S("Delete this note?"), .Kind = Kind::Warning, .Buttons = remove, .ButtonCount = 2, .DefaultButton = 1 });
            if (Button(S("unsaved"), S("Unsaved changes")))
                show({ .Message = S("Save changes before closing?"), .Kind = Kind::Question, .Buttons = save, .ButtonCount = 3 });
            UI::EndContainer();
            Note(S("message_result"), g->MessageStatus);
            EndStage();
        }

        void ShellResult(const Desktop::Result& result) { g->ShellStatus = Outcome(result); }

        void Build(PageId)
        {
            if (!g->Text) Prepare();
            StoryHeader(S("PLATFORM"), S("Desktop"), S("Native dialogs, external applications, the clipboard and system directories."));
            Files();
            Messages();
            BeginSection(S("shell"), S("Open and reveal"));
            Row();
            if (Button(S("open_url"), S("Visit example.org"))) Desktop::OpenUrl(S("https://example.org/"), ShellResult);
            if (Button(S("open_path"), S("Open with default app"), !g->Count)) Desktop::OpenPath(g->Paths[0], ShellResult);
            if (Button(S("reveal_path"), S("Reveal selection"), !g->Count)) Desktop::RevealPath(g->Paths[0], ShellResult);
            UI::EndContainer();
            Note(S("shell_result"), g->ShellStatus);
            EndStage();

            BeginSection(S("clipboard"), S("Clipboard"));
            Row();
            UI::TextInput::Build(S("clipboard_text"), g->Text, UI::TextInput::Options{}.Width(UI::SizePixels(UI::Sp(280))));
            if (Button(S("copy_text"), S("Copy")))
            {
                const SString text = UI::TextInput::Text(g->Text);
                g->ClipboardStatus = Clipboard::SetText(SString_Cstr(text), SString_Length(text)) ? S("Copied") : S("Nothing copied");
            }
            if (Button(S("paste_text"), S("Paste")))
            {
                u32 length = 0;
                const SChar* text = Clipboard::GetText(UI::GetArena(), &length);
                if (text) UI::TextInput::SetText(g->Text, text, length);
                g->ClipboardStatus = text ? S("Pasted") : S("No text available");
            }
            UI::EndContainer();
            Note(S("clipboard_result"), g->ClipboardStatus);
            EndStage();

            BeginSection(S("directories"), S("System directories"));
            for (const auto& folder : g->Folders)
            {
                UI::BeginContainer(folder.Name, RowOptions());
                UI::Text(S("name"), Label(folder.Name), UI::TextOptions{}.Width(UI::SizePixels(UI::Sp(110))));
                if (Button(S("reveal"), S("Reveal"), !folder.Path)) Desktop::RevealPath(folder.Path, ShellResult);
                Note(S("path"), folder.Path ? folder.Path : S("Unavailable"));
                UI::EndContainer();
            }
            EndStage();
        }
    }

    const DomainModule DesktopModule = { Initialize, Build, nullptr, Shutdown };
}
