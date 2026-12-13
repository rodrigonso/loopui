#include "loopui/pch_platform.h"
#include "loopui/platform/desktop/desktop_internal.h"
#include <commctrl.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <shellapi.h>

#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace Desktop::Internal
{
    constexpr HRESULT c_cancelled = HRESULT_FROM_WIN32(ERROR_CANCELLED);

    static HRESULT SetFilters(Request* r, IFileDialog* dialog)
    {
        const auto& o = r->Input;
        if (!o.FilterCount) return S_OK;
        const u32 count = o.FilterCount + (o.AllowOtherTypes ? 1 : 0);
        auto* specs = SArena_PushArray<COMDLG_FILTERSPEC>(r->Arena, count);
        for (u32 i = 0; i < o.FilterCount; ++i)
        {
            const auto& f = o.Filters[i];
            size_t size = 0;
            for (u32 j = 0; j < f.ExtensionCount; ++j) size += 3 + SStr_Length(f.Extensions[j]);
            auto* pattern = SArena_PushArrayRaw<wchar_t>(r->Arena, size);
            wchar_t* p = pattern;
            for (u32 j = 0; j < f.ExtensionCount; ++j)
            {
                if (j) *p++ = L';';
                *p++ = L'*';
                *p++ = L'.';
                for (const SChar* s = f.Extensions[j]; *s; ++s) *p++ = (wchar_t)*s;
            }
            *p = 0;
            specs[i] = { ToWide(f.Name), pattern };
        }
        if (o.AllowOtherTypes) specs[o.FilterCount] = { L"All files", L"*.*" };
        return dialog->SetFileTypes(count, specs);
    }

    static HRESULT Files(Request* r)
    {
        const Options& o = r->Input;
        const bool save = o.Op == Operation::SaveFile;
        Win32::ComObject<IFileDialog> dialog;
        HRESULT hr = ::CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
            IID_IFileDialog, (void**)dialog.Out());
        if (FAILED(hr)) return hr;
        FILEOPENDIALOGOPTIONS flags = 0;
        hr = dialog->GetOptions(&flags);
        if (FAILED(hr)) return hr;
        flags |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | FOS_PATHMUSTEXIST;
        if (o.Multiple) flags |= FOS_ALLOWMULTISELECT;
        if (o.Op == Operation::PickFolder) flags |= FOS_PICKFOLDERS;
        if (save) flags |= FOS_OVERWRITEPROMPT;
        if (save && o.FilterCount && !o.AllowOtherTypes) flags |= FOS_STRICTFILETYPES;
        if (FAILED(hr = dialog->SetOptions(flags))) return hr;
        if (o.Title && FAILED(hr = dialog->SetTitle(ToWide(o.Title)))) return hr;
        if (o.Name && FAILED(hr = dialog->SetFileName(ToWide(o.Name)))) return hr;
        if (FAILED(hr = SetFilters(r, dialog.Get()))) return hr;
        if (o.Extension && FAILED(hr = dialog->SetDefaultExtension(ToWide(o.Extension)))) return hr;
        if (o.Directory)
        {
            Win32::ComObject<IShellItem> folder;
            if (SUCCEEDED(::SHCreateItemFromParsingName(ToWide(o.Directory), nullptr, IID_IShellItem, (void**)folder.Out())))
                dialog->SetFolder(folder.Get());
        }
        if (SAtomicLoad(&r->Cancelled)) return c_cancelled;
        r->Dialog = dialog.Get();
        hr = dialog->Show((HWND)r->Owner.Value);
        r->Dialog = nullptr;
        if (FAILED(hr)) return hr;

        DWORD count = 1;
        Win32::ComObject<IShellItemArray> items;
        if (o.Multiple)
        {
            Win32::ComObject<IFileOpenDialog> open;
            if (FAILED(hr = dialog->QueryInterface(IID_IFileOpenDialog, (void**)open.Out()))) return hr;
            if (FAILED(hr = open->GetResults(items.Out()))) return hr;
            if (FAILED(hr = items->GetCount(&count))) return hr;
        }
        if (!count || count > MaxPaths) return HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW);
        auto** paths = SArena_PushArray<const SChar*>(r->Arena, count);
        for (DWORD i = 0; i < count; ++i)
        {
            Win32::ComObject<IShellItem> item;
            hr = o.Multiple ? items->GetItemAt(i, item.Out()) : dialog->GetResult(item.Out());
            if (FAILED(hr)) return hr;
            PWSTR path = nullptr;
            if (FAILED(hr = item->GetDisplayName(SIGDN_FILESYSPATH, &path))) return hr;
            const size_t length = wcslen(path);
            SChar* copy = AllocatePath(r->Arena, length);
            if (copy) memcpy(copy, path, length * sizeof(SChar));
            ::CoTaskMemFree(path);
            if (!copy) return HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW);
            paths[i] = copy;
        }
        r->Output.Paths = paths;
        r->Output.PathCount = count;
        return S_OK;
    }

    static void CloseDialog(HWND window)
    {
        if (!::PostMessageW(window, WM_CLOSE, 0, 0)) ::SendMessageW(window, WM_CLOSE, 0, 0);
    }

    static HRESULT CALLBACK OnMessage(HWND window, UINT message, WPARAM, LPARAM, LONG_PTR data)
    {
        auto* r = (Request*)data;
        if (message == TDN_CREATED)
        {
            r->Dialog = window;
            if (SAtomicLoad(&r->Cancelled)) CloseDialog(window);
        }
        if (message == TDN_DESTROYED) r->Dialog = nullptr;
        return S_OK;
    }

    static HRESULT Message(Request* r)
    {
        const auto& m = r->Input.Message;
        TASKDIALOGCONFIG config = {};
        config.cbSize = sizeof(config);
        config.hwndParent = (HWND)r->Owner.Value;
        config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
        config.pszWindowTitle = ToWide(m.Title);
        config.pszMainInstruction = ToWide(m.Message);
        config.pszContent = ToWide(m.Detail);
        if (m.Kind == MessageKind::Warning) config.pszMainIcon = TD_WARNING_ICON;
        if (m.Kind == MessageKind::Error) config.pszMainIcon = TD_ERROR_ICON;
        if (m.Kind == MessageKind::Information) config.pszMainIcon = TD_INFORMATION_ICON;
        config.pfCallback = OnMessage;
        config.lpCallbackData = (LONG_PTR)r;
        constexpr int firstId = 100;
        if (m.ButtonCount)
        {
            auto* buttons = SArena_PushArray<TASKDIALOG_BUTTON>(r->Arena, m.ButtonCount);
            for (u32 i = 0; i < m.ButtonCount; ++i) buttons[i] = { firstId + (int)i, ToWide(m.Buttons[i].Label) };
            config.pButtons = buttons;
            config.cButtons = m.ButtonCount;
            config.nDefaultButton = firstId + (int)m.DefaultButton;
        }
        int clicked = 0;
        HRESULT hr = ::TaskDialogIndirect(&config, &clicked, nullptr, nullptr);
        if (FAILED(hr)) return hr;
        if (clicked == IDCANCEL) return c_cancelled;
        r->Output.ButtonIndex = m.ButtonCount ? (u32)(clicked - firstId) : 0;
        return S_OK;
    }

    static HRESULT Execute(const Request* r)
    {
        const auto& o = r->Input;
        const wchar_t* target = ToWide(o.Target);
        if (o.Op == Operation::RevealPath)
        {
            PIDLIST_ABSOLUTE item = nullptr;
            HRESULT hr = ::SHParseDisplayName(target, nullptr, &item, 0, nullptr);
            if (FAILED(hr)) return hr;
            hr = ::SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
            ::CoTaskMemFree(item);
            return hr;
        }
        if (o.Op == Operation::OpenPath && ::GetFileAttributesW(target) == INVALID_FILE_ATTRIBUTES)
            return HRESULT_FROM_WIN32(::GetLastError());
        SHELLEXECUTEINFOW info = {};
        info.cbSize = sizeof(info);
        info.hwnd = (HWND)r->Owner.Value;
        info.fMask = SEE_MASK_FLAG_NO_UI;
        info.lpVerb = L"open";
        info.lpFile = target;
        info.nShow = SW_SHOWNORMAL;
        return ::ShellExecuteExW(&info) ? S_OK : HRESULT_FROM_WIN32(::GetLastError());
    }

    void Present(Request* r)
    {
        HRESULT hr;
        switch (r->Input.Op)
        {
        case Operation::Message: hr = Message(r); break;
        case Operation::OpenUrl:
        case Operation::OpenPath:
        case Operation::RevealPath: hr = Execute(r); break;
        default: hr = Files(r); break;
        }
        if (hr == c_cancelled) Complete(r, Status::Cancelled);
        else if (FAILED(hr)) Complete(r, Status::Failed, (u32)hr);
        else Complete(r, Status::Accepted);
    }

    void Dismiss(Request* r)
    {
        // Post to the dialog itself: a synchronous IFileDialog::Close from the owner's
        // re-entrant window procedure can return S_OK without ending Show's modal loop.
        HWND window = (HWND)r->Dialog;
        if (r->Input.Op != Operation::Message)
        {
            auto* dialog = (IFileDialog*)r->Dialog;
            Win32::ComObject<IOleWindow> native;
            window = nullptr;
            if (SUCCEEDED(dialog->QueryInterface(IID_IOleWindow, (void**)native.Out()))) native->GetWindow(&window);
            if (!window)
            {
                dialog->Close(c_cancelled);
                return;
            }
        }
        CloseDialog(window);
    }
}
