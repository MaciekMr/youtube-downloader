#include "gui/Gui.hpp"

#ifdef YTDL_GUI_WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <combaseapi.h> // CLSID_FileOpenDialog

#include <atomic>
#include <chrono>
#include <codecvt>
#include <locale>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "comctl32.lib")

namespace ytdl::gui {
namespace {

enum ControlId {
    ID_URL = 100, ID_MODE, ID_AUDIO, ID_VIDEO, ID_VIDEO_FORMAT,
    ID_RESOLUTION, ID_AUDIO_CODEC, ID_AUDIO_BITRATE, ID_START, ID_SETTINGS,
    ID_CANCEL = 111, ID_LOG = 112,
    CFG_OUTPUT = 200, CFG_FFMPEG, CFG_YTDLP, CFG_COOKIES,
    CFG_INSTANCE,
    // Browse buttons are numbered as their edit control + 20.
    CFG_OUTPUT_BROWSE = 220, CFG_FFMPEG_BROWSE, CFG_YTDLP_BROWSE, CFG_COOKIES_BROWSE,
    CFG_SAVE = 250, CFG_CANCEL
};

constexpr UINT WM_APP_LOG = WM_APP + 1;
constexpr UINT WM_APP_JOB_DONE = WM_APP + 2;

struct JobSpec {
    std::wstring label;
    std::vector<std::wstring> args;
};

struct Config {
    std::wstring output = L"downloads";
    std::wstring ffmpeg;
    std::wstring yt_dlp;
    std::wstring cookies;
    std::wstring instance = L"https://yewtu.be";
};

Config g_config;

// Shared GUI/runtime state. The worker thread only touches g_log_text,
// g_cancel_requested and g_running_job; the UI thread owns g_main_window.
std::mutex g_log_mutex;
std::wstring g_log_text;
HWND g_main_window = nullptr;
std::atomic<bool> g_cancel_requested{false};
std::atomic<bool> g_job_busy{false};
std::thread* g_worker_thread = nullptr;

struct RunningJob {
    HANDLE process = nullptr;
    HANDLE job = nullptr;
};
std::mutex g_running_job_mutex;
RunningJob g_running_job;

struct ConfigFileRow {
    const wchar_t* label;
    int edit_id;
    int browse_id;
    const std::wstring* value;
    const wchar_t* dialog_title;
    const wchar_t* filter;
};

HWND create_edit(HWND parent, int id, int x, int y, int width) {
    return CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                           x, y, width, 24, parent,
                           reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                           GetModuleHandleW(nullptr), nullptr);
}

HWND create_combo(HWND parent, int id, int x, int y, int width) {
    return CreateWindowExW(WS_EX_CLIENTEDGE, L"COMBOBOX", L"",
                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
                           x, y, width, 200, parent,
                           reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                           GetModuleHandleW(nullptr), nullptr);
}

HWND create_button(HWND parent, const wchar_t* text, int x, int y, int width, int id) {
    return CreateWindowW(L"BUTTON", text,
                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                         x, y, width, 24, parent,
                         reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                         GetModuleHandleW(nullptr), nullptr);
}

std::wstring utf8_to_wide(const std::string& value) {
    std::wstring_convert<std::codecvt_utf8_utf16<wchar_t>> converter;
    return converter.from_bytes(value);
}

std::string wide_to_utf8(const std::wstring& value) {
    std::wstring_convert<std::codecvt_utf8_utf16<wchar_t>> converter;
    return converter.to_bytes(value);
}

std::string control_text(HWND window, int id) {
    HWND control = GetDlgItem(window, id);
    const int length = GetWindowTextLengthW(control);
    std::wstring value(static_cast<size_t>(length + 1), L'\0');
    GetWindowTextW(control, value.data(), length + 1);
    value.resize(static_cast<size_t>(length));
    return wide_to_utf8(value);
}

void combo_item(HWND combo, const wchar_t* text) {
    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text));
}

std::wstring quote_argument(const std::wstring& value) {
    std::wstring result = L"\"";
    size_t backslashes = 0;
    for (wchar_t ch : value) {
        if (ch == L'\\') ++backslashes;
        else if (ch == L'"') {
            result.append(backslashes * 2 + 1, L'\\');
            result.push_back(L'"');
            backslashes = 0;
        } else {
            result.append(backslashes, L'\\');
            result.push_back(ch);
            backslashes = 0;
        }
    }
    result.append(backslashes * 2, L'\\');
    result.push_back(L'"');
    return result;
}

std::wstring browse_folder(HWND owner) {
    wchar_t path[MAX_PATH]{};
    BROWSEINFOW info{};
    info.hwndOwner = owner;
    info.lpszTitle = L"Wybierz folder";
    info.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE folder = SHBrowseForFolderW(&info);
    if (!folder) return {};
    if (!SHGetPathFromIDListW(folder, path)) {
        CoTaskMemFree(folder);
        return {};
    }
    CoTaskMemFree(folder);
    return path;
}

std::wstring browse_file(HWND owner, const wchar_t* title, const wchar_t* filter) {
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&dialog)))) {
        return {};
    }
    dialog->SetTitle(title);
    if (filter && *filter) {
        COMDLG_FILTERSPEC spec{};
        spec.pszName = title;
        spec.pszSpec = filter;
        dialog->SetFileTypes(1, &spec);
    }
    std::wstring result;
    if (SUCCEEDED(dialog->Show(owner))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item)) && item) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                result = path;
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dialog->Release();
    return result;
}

std::wstring timestamp_text() {
    const auto now = std::chrono::system_clock::now();
    const auto days = std::chrono::time_point_cast<std::chrono::seconds>(now).time_since_epoch();
    const auto secs = std::chrono::duration_cast<std::chrono::seconds>(days).count() % 86400;
    const int hour = static_cast<int>(secs / 3600);
    const int minute = static_cast<int>((secs / 60) % 60);
    const int second = static_cast<int>(secs % 60);
    wchar_t buffer[16]{};
    wsprintfW(buffer, L"[%02d:%02d:%02d] ", hour, minute, second);
    return buffer;
}

// Thread-safe log: called from both the UI and worker threads; the actual
// edit update happens on the UI thread via WM_APP_LOG.
void log_line(const std::wstring& line) {
    {
        std::lock_guard<std::mutex> lock(g_log_mutex);
        if (!g_log_text.empty()) g_log_text += L"\r\n";
        g_log_text += timestamp_text() + line;
    }
    if (g_main_window) PostMessageW(g_main_window, WM_APP_LOG, 0, 0);
}

void refresh_log(HWND window) {
    std::wstring text;
    {
        std::lock_guard<std::mutex> lock(g_log_mutex);
        text = g_log_text;
    }
    HWND log = GetDlgItem(window, ID_LOG);
    SetWindowTextW(log, text.c_str());
    const int length = GetWindowTextLengthW(log);
    SendMessageW(log, EM_SETSEL, length, length);
    SendMessageW(log, EM_SCROLLCARET, 0, 0);
}

std::string codec_format(const std::string& codec) {
    if (codec == "M4A") return "m4a";
    if (codec == "MP3") return "mp3";
    if (codec == "AAC") return "aac";
    if (codec == "Opus") return "opus";
    if (codec == "FLAC") return "flac";
    return "wav";
}

// Runs the downloader as a child process inside a job object, so a cancel can
// terminate the whole tree (child + yt-dlp/ffmpeg grandchildren).
// Returns: 0 = success, -1 = cancelled, >0 = exit code.
int run_job(const std::vector<std::wstring>& args) {
    wchar_t exe_path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    std::wstring command = quote_argument(exe_path);
    for (const auto& arg : args) command += L" " + quote_argument(arg);

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    std::vector<wchar_t> mutable_command(command.begin(), command.end());
    mutable_command.push_back(L'\0');
    if (!CreateProcessW(nullptr, mutable_command.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
        return static_cast<int>(GetLastError() ? GetLastError() : 1);
    }
    CloseHandle(process.hThread);

    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
        if (!AssignProcessToJobObject(job, process.hProcess)) {
            CloseHandle(job);
            job = nullptr;
        }
    }

    {
        std::lock_guard<std::mutex> lock(g_running_job_mutex);
        g_running_job = {process.hProcess, job};
    }

    // Pump messages while waiting so the window stays responsive even when
    // the worker thread is the caller in an emergency.
    int status = 1;
    for (;;) {
        const DWORD wait = WaitForSingleObject(process.hProcess, 250);
        if (wait == WAIT_OBJECT_0) {
            DWORD exit_code = 1;
            GetExitCodeProcess(process.hProcess, &exit_code);
            status = static_cast<int>(exit_code);
            break;
        }
        if (g_cancel_requested.load()) {
            if (job) TerminateJobObject(job, ERROR_CANCELLED);
            else TerminateProcess(process.hProcess, ERROR_CANCELLED);
            WaitForSingleObject(process.hProcess, INFINITE);
            status = -1;
            break;
        }
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }

    {
        std::lock_guard<std::mutex> lock(g_running_job_mutex);
        g_running_job = {};
    }
    CloseHandle(process.hProcess);
    if (job) CloseHandle(job);
    return status;
}

// Worker thread body: runs every job sequentially, posts results to the UI.
// Result: 0 = all OK, 1 = at least one failure, 2 = cancelled.
void run_worker(const std::vector<JobSpec>& jobs) {
    int failed = 0;
    for (const JobSpec& job : jobs) {
        if (g_cancel_requested.load()) {
            PostMessageW(g_main_window, WM_APP_JOB_DONE, 2, 0);
            return;
        }
        log_line(job.label + L": start");
        const int status = run_job(job.args);
        if (status == -1) {
            log_line(job.label + L": anulowane");
            PostMessageW(g_main_window, WM_APP_JOB_DONE, 2, 0);
            return;
        }
        if (status == 0) {
            log_line(job.label + L": zakonczone");
        } else {
            ++failed;
            log_line(job.label + L": blad (kod " + std::to_wstring(status) + L")");
        }
    }
    PostMessageW(g_main_window, WM_APP_JOB_DONE, failed > 0 ? 1 : 0, 0);
}

LRESULT CALLBACK config_proc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_CREATE: {
        CreateWindowW(L"STATIC", L"Folder pobierania:", WS_CHILD | WS_VISIBLE,
                      20, 18, 130, 20, dialog, nullptr, nullptr, nullptr);
        create_edit(dialog, CFG_OUTPUT, 150, 15, 290);
        SetWindowTextW(GetDlgItem(dialog, CFG_OUTPUT), g_config.output.c_str());
        create_button(dialog, L"Wybierz folder...", 450, 15, 120, CFG_OUTPUT_BROWSE);

        static const ConfigFileRow rows[] = {
            {L"FFmpeg:", CFG_FFMPEG, CFG_FFMPEG_BROWSE, &g_config.ffmpeg,
             L"Wybierz plik FFmpeg", L"ffmpeg.exe"},
            {L"yt-dlp:", CFG_YTDLP, CFG_YTDLP_BROWSE, &g_config.yt_dlp,
             L"Wybierz plik yt-dlp", L"yt-dlp.exe"},
            {L"Cookies:", CFG_COOKIES, CFG_COOKIES_BROWSE, &g_config.cookies,
             L"Wybierz plik cookies", L"cookies.txt"},
        };
        int y = 52;
        for (const ConfigFileRow& row : rows) {
            CreateWindowW(L"STATIC", row.label, WS_CHILD | WS_VISIBLE,
                          20, y + 3, 130, 20, dialog, nullptr, nullptr, nullptr);
            create_edit(dialog, row.edit_id, 150, y, 290);
            SetWindowTextW(GetDlgItem(dialog, row.edit_id), row.value->c_str());
            create_button(dialog, L"Wybierz plik...", 450, y, 120, row.browse_id);
            y += 34;
        }
        CreateWindowW(L"STATIC", L"Instancja Invidious:", WS_CHILD | WS_VISIBLE,
                      20, y + 3, 130, 20, dialog, nullptr, nullptr, nullptr);
        create_edit(dialog, CFG_INSTANCE, 150, y, 420);
        SetWindowTextW(GetDlgItem(dialog, CFG_INSTANCE), g_config.instance.c_str());
        y += 46;
        CreateWindowW(L"BUTTON", L"Zapisz", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                      300, y, 120, 32, dialog,
                      reinterpret_cast<HMENU>(static_cast<INT_PTR>(CFG_SAVE)), nullptr, nullptr);
        CreateWindowW(L"BUTTON", L"Anuluj", WS_CHILD | WS_VISIBLE,
                      430, y, 120, 32, dialog,
                      reinterpret_cast<HMENU>(static_cast<INT_PTR>(CFG_CANCEL)), nullptr, nullptr);
        return 0;
    }
    case WM_COMMAND: {
        if (LOWORD(wparam) == CFG_OUTPUT_BROWSE) {
            const std::wstring selected = browse_folder(dialog);
            if (!selected.empty()) {
                SetWindowTextW(GetDlgItem(dialog, CFG_OUTPUT), selected.c_str());
            }
            return 0;
        }
        static const ConfigFileRow rows[] = {
            {L"FFmpeg:", CFG_FFMPEG, CFG_FFMPEG_BROWSE, &g_config.ffmpeg,
             L"Wybierz plik FFmpeg", L"ffmpeg.exe"},
            {L"yt-dlp:", CFG_YTDLP, CFG_YTDLP_BROWSE, &g_config.yt_dlp,
             L"Wybierz plik yt-dlp", L"yt-dlp.exe"},
            {L"Cookies:", CFG_COOKIES, CFG_COOKIES_BROWSE, &g_config.cookies,
             L"Wybierz plik cookies", L"cookies.txt"},
        };
        for (const auto& row : rows) {
            if (LOWORD(wparam) == row.browse_id) {
                const std::wstring selected = browse_file(dialog, row.dialog_title, row.filter);
                if (!selected.empty()) {
                    SetWindowTextW(GetDlgItem(dialog, row.edit_id), selected.c_str());
                }
                return 0;
            }
        }
        if (LOWORD(wparam) == CFG_SAVE) {
            g_config.output = utf8_to_wide(control_text(dialog, CFG_OUTPUT));
            g_config.ffmpeg = utf8_to_wide(control_text(dialog, CFG_FFMPEG));
            g_config.yt_dlp = utf8_to_wide(control_text(dialog, CFG_YTDLP));
            g_config.cookies = utf8_to_wide(control_text(dialog, CFG_COOKIES));
            g_config.instance = utf8_to_wide(control_text(dialog, CFG_INSTANCE));
            DestroyWindow(dialog);
        } else if (LOWORD(wparam) == CFG_CANCEL) {
            DestroyWindow(dialog);
        }
        return 0;
    }
    }
    return DefWindowProcW(dialog, message, wparam, lparam);
}

void open_config(HWND owner) {
    static WNDCLASSW config_class{};
    if (!config_class.lpfnWndProc) {
        config_class.lpfnWndProc = config_proc;
        config_class.hInstance = GetModuleHandleW(nullptr);
        config_class.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
        config_class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        config_class.lpszClassName = L"YoutubeDownloaderConfig";
        RegisterClassW(&config_class);
    }
    HWND dialog = CreateWindowExW(WS_EX_DLGMODALFRAME, config_class.lpszClassName,
                                  L"Konfiguracja", WS_CAPTION | WS_SYSMENU,
                                  CW_USEDEFAULT, CW_USEDEFAULT, 590, 320,
                                  owner, nullptr, config_class.hInstance, nullptr);
    ShowWindow(dialog, SW_SHOW);
}

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_CREATE: {
        INITCOMMONCONTROLSEX controls{};
        controls.dwSize = sizeof(controls);
        controls.dwICC = ICC_WIN95_CLASSES;
        InitCommonControlsEx(&controls);

        CreateWindowW(L"STATIC", L"YouTube URL:", WS_CHILD | WS_VISIBLE,
                      20, 18, 120, 20, window, nullptr, nullptr, nullptr);
        create_edit(window, ID_URL, 140, 15, 460);

        CreateWindowW(L"STATIC", L"Tryb:", WS_CHILD | WS_VISIBLE,
                      20, 52, 120, 20, window, nullptr, nullptr, nullptr);
        HWND mode = create_combo(window, ID_MODE, 140, 49, 170);
        combo_item(mode, L"Direct");
        combo_item(mode, L"Local (yt-dlp)");
        combo_item(mode, L"Invidious");
        SendMessageW(mode, CB_SETCURSEL, 0, 0);

        CreateWindowW(L"BUTTON", L"⚙", WS_CHILD | WS_VISIBLE,
                      560, 47, 40, 28, window,
                      reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SETTINGS)), nullptr, nullptr);

        CreateWindowW(L"BUTTON", L"Audio", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                      140, 82, 90, 24, window,
                      reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_AUDIO)), nullptr, nullptr);
        SendMessageW(GetDlgItem(window, ID_AUDIO), BM_SETCHECK, BST_CHECKED, 0);
        CreateWindowW(L"BUTTON", L"Wideo", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                      240, 82, 90, 24, window,
                      reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_VIDEO)), nullptr, nullptr);

        CreateWindowW(L"STATIC", L"Format wideo:", WS_CHILD | WS_VISIBLE,
                      20, 116, 120, 20, window, nullptr, nullptr, nullptr);
        HWND video_format = create_combo(window, ID_VIDEO_FORMAT, 140, 113, 120);
        combo_item(video_format, L"MP4");
        SendMessageW(video_format, CB_SETCURSEL, 0, 0);

        CreateWindowW(L"STATIC", L"Rozdzielczość:", WS_CHILD | WS_VISIBLE,
                      280, 116, 120, 20, window, nullptr, nullptr, nullptr);
        HWND resolution = create_combo(window, ID_RESOLUTION, 400, 113, 140);
        for (const wchar_t* item : {L"best", L"2160p", L"1440p", L"1080p", L"720p", L"480p"}) {
            combo_item(resolution, item);
        }
        SendMessageW(resolution, CB_SETCURSEL, 3, 0);

        CreateWindowW(L"STATIC", L"Kodek audio:", WS_CHILD | WS_VISIBLE,
                      20, 150, 120, 20, window, nullptr, nullptr, nullptr);
        HWND audio_codec = create_combo(window, ID_AUDIO_CODEC, 140, 147, 120);
        for (const wchar_t* item : {L"MP3", L"M4A", L"AAC", L"Opus", L"FLAC", L"WAV"}) {
            combo_item(audio_codec, item);
        }
        SendMessageW(audio_codec, CB_SETCURSEL, 0, 0);

        CreateWindowW(L"STATIC", L"Jakość audio:", WS_CHILD | WS_VISIBLE,
                      280, 150, 120, 20, window, nullptr, nullptr, nullptr);
        HWND bitrate = create_combo(window, ID_AUDIO_BITRATE, 400, 147, 140);
        for (const wchar_t* item : {L"320k", L"256k", L"192k", L"128k", L"96k", L"64k"}) {
            combo_item(bitrate, item);
        }
        SendMessageW(bitrate, CB_SETCURSEL, 2, 0);

        CreateWindowW(L"BUTTON", L"Pobierz", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                      140, 205, 160, 32, window,
                      reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_START)), nullptr, nullptr);
        CreateWindowW(L"BUTTON", L"Anuluj", WS_CHILD | WS_VISIBLE | WS_DISABLED,
                      310, 205, 120, 32, window,
                      reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_CANCEL)), nullptr, nullptr);

        CreateWindowW(L"STATIC", L"Aktywność:", WS_CHILD | WS_VISIBLE,
                      20, 250, 200, 20, window, nullptr, nullptr, nullptr);
        CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                        WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL
                            | WS_VSCROLL | WS_TABSTOP,
                        20, 272, 600, 258, window,
                        reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_LOG)), nullptr, nullptr);
        g_main_window = window;
        log_line(L"Aplikacja gotowa. Wklej adres YouTube i kliknij „Pobierz”.");
        PostMessageW(window, WM_APP_LOG, 0, 0);
        return 0;
    }
    case WM_APP_LOG:
        refresh_log(window);
        return 0;
    case WM_APP_JOB_DONE: {
        if (g_worker_thread) {
            g_worker_thread->join();
            delete g_worker_thread;
            g_worker_thread = nullptr;
        }
        g_job_busy.store(false);
        EnableWindow(GetDlgItem(window, ID_START), TRUE);
        EnableWindow(GetDlgItem(window, ID_CANCEL), FALSE);
        const int result = static_cast<int>(wparam);
        if (result == 0) {
            log_line(L"Pobieranie zakończone.");
            MessageBoxW(window, L"Pobieranie zakończone.", L"Youtube Downloader",
                        MB_OK | MB_ICONINFORMATION);
        } else if (result == 1) {
            log_line(L"Pobieranie zakończone z błędami — sprawdź logi powyżej.");
            MessageBoxW(window, L"Co najmniej jedno zadanie nie powiodło się.",
                        L"Youtube Downloader", MB_OK | MB_ICONERROR);
        } else {
            log_line(L"Pobieranie anulowane.");
        }
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wparam) == ID_CANCEL) {
            if (g_job_busy.load()) {
                g_cancel_requested.store(true);
                EnableWindow(GetDlgItem(window, ID_CANCEL), FALSE);
                log_line(L"Anulowanie pobierania... (kończenie trwającego procesu)");
            }
            break;
        }
        if (LOWORD(wparam) == ID_SETTINGS) {
            open_config(window);
            return 0;
        }
        if (LOWORD(wparam) == ID_START) {
            const std::string url = control_text(window, ID_URL);
            if (url.empty()) {
                MessageBoxW(window, L"Podaj adres YouTube.", L"Brak URL", MB_OK | MB_ICONWARNING);
                return 0;
            }
            const bool audio = SendMessageW(GetDlgItem(window, ID_AUDIO), BM_GETCHECK, 0, 0) == BST_CHECKED;
            const bool video = SendMessageW(GetDlgItem(window, ID_VIDEO), BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (!audio && !video) {
                MessageBoxW(window, L"Zaznacz audio, wideo lub oba.", L"Brak typu",
                            MB_OK | MB_ICONWARNING);
                return 0;
            }
            if (g_worker_thread) {
                MessageBoxW(window, L"Pobieranie jest już w toku.", L"Praca w toku",
                            MB_OK | MB_ICONINFORMATION);
                return 0;
            }

            const int mode_index = static_cast<int>(SendMessageW(GetDlgItem(window, ID_MODE), CB_GETCURSEL, 0, 0));
            const wchar_t* mode = mode_index == 1 ? L"local" : (mode_index == 2 ? L"invidious" : L"direct");
            const std::string resolution = control_text(window, ID_RESOLUTION);
            const std::string audio_codec = control_text(window, ID_AUDIO_CODEC);
            const std::string bitrate = control_text(window, ID_AUDIO_BITRATE);

            std::vector<JobSpec> jobs;
            // Jeden job wideo z --extract-audio gdy zaznaczono oba - audio
            // powstaje z pliku mp4 (ffmpeg), bez drugiego pobierania ze źródła.
            if (audio && video) {
                std::vector<std::wstring> args = {
                    L"--mode", mode, L"--video", L"--url", utf8_to_wide(url),
                    L"--output", g_config.output,
                    L"--resolution", utf8_to_wide(resolution),
                    L"--bitrate", utf8_to_wide(bitrate),
                    L"--extract-audio", utf8_to_wide(codec_format(audio_codec))
                };
                if (!g_config.ffmpeg.empty()) args.insert(args.end(), {L"--ffmpeg", g_config.ffmpeg});
                if (!g_config.yt_dlp.empty()) args.insert(args.end(), {L"--yt-dlp", g_config.yt_dlp});
                if (!g_config.cookies.empty()) args.insert(args.end(), {L"--cookies", g_config.cookies});
                if (mode_index == 2) args.insert(args.end(), {L"--instance", g_config.instance});
                jobs.push_back({L"Wideo + audio", std::move(args)});
            }
            else if (audio) {
                std::vector<std::wstring> args = {
                    L"--mode", mode, L"--url", utf8_to_wide(url),
                    L"--output", g_config.output,
                    L"--format", utf8_to_wide(codec_format(audio_codec)),
                    L"--bitrate", utf8_to_wide(bitrate)
                };
                if (!g_config.ffmpeg.empty()) args.insert(args.end(), {L"--ffmpeg", g_config.ffmpeg});
                if (!g_config.yt_dlp.empty()) args.insert(args.end(), {L"--yt-dlp", g_config.yt_dlp});
                if (!g_config.cookies.empty()) args.insert(args.end(), {L"--cookies", g_config.cookies});
                if (mode_index == 2) args.insert(args.end(), {L"--instance", g_config.instance});
                jobs.push_back({L"Audio", std::move(args)});
            }
            if (video) {
                std::vector<std::wstring> args = {
                    L"--mode", mode, L"--video", L"--url", utf8_to_wide(url),
                    L"--output", g_config.output,
                    L"--resolution", utf8_to_wide(resolution),
                    L"--bitrate", utf8_to_wide(bitrate)
                };
                if (!g_config.ffmpeg.empty()) args.insert(args.end(), {L"--ffmpeg", g_config.ffmpeg});
                if (!g_config.yt_dlp.empty()) args.insert(args.end(), {L"--yt-dlp", g_config.yt_dlp});
                if (!g_config.cookies.empty()) args.insert(args.end(), {L"--cookies", g_config.cookies});
                if (mode_index == 2) args.insert(args.end(), {L"--instance", g_config.instance});
                jobs.push_back({L"Wideo", std::move(args)});
            }

            g_cancel_requested.store(false);
            g_job_busy.store(true);
            EnableWindow(GetDlgItem(window, ID_START), FALSE);
            EnableWindow(GetDlgItem(window, ID_CANCEL), TRUE);

            const std::wstring url_wide = utf8_to_wide(url);
            log_line(L"Rozpoczynam pobieranie: " + url_wide);
            log_line(L"Tryb: " + std::wstring(mode)
                     + L" | Audio: " + std::wstring(audio ? L"tak" : L"nie")
                     + L" | Wideo: " + std::wstring(video ? L"tak" : L"nie"));
            g_worker_thread = new std::thread(run_worker, jobs);
        }
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

} // namespace

int run() {
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW window_class{};
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    window_class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    window_class.lpszClassName = L"YoutubeDownloaderGui";
    if (!RegisterClassW(&window_class)) return 1;

    HWND window = CreateWindowExW(0, window_class.lpszClassName, L"Youtube Downloader",
                                  WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                                  CW_USEDEFAULT, CW_USEDEFAULT, 640, 570,
                                  nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    ShowWindow(window, SW_SHOW);
    UpdateWindow(window);

    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return static_cast<int>(message.wParam);
}

} // namespace ytdl::gui

#else
namespace ytdl::gui {
int run() { return 1; }
}
#endif
