# YouTube Audio/Video Downloader (C++)

Aplikacja CLI pobierająca audio albo wideo przez publiczne API Invidious, własny tryb direct albo lokalnie przez `yt-dlp`.

## Wymagania

- CMake 3.20+
- kompilator C++20
- OpenSSL
- FFmpeg dostępne w `PATH` (lub obok aplikacji)
- `yt-dlp` dla trybu lokalnego
- Internet

Projekt pobiera automatycznie biblioteki `nlohmann/json` i `cpp-httplib`
przez CMake FetchContent.

## Budowanie

```powershell
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Uruchomienie programu bez argumentów otwiera okno GUI:

```powershell
.\build\Release\youtube-downloader.exe
```

CMake domyślnie szuka Qt. Gdy Qt5/Qt6 jest zainstalowane, budowana jest wersja Qt.
Na Windowsie bez Qt używany jest natywny interfejs Win32. Backend można też
wybrać jawnie:

```powershell
cmake -S . -B build-qt -DYTDL_GUI_BACKEND=qt
cmake -S . -B build-win32 -DYTDL_GUI_BACKEND=win32
cmake -S . -B build-cli -DYTDL_GUI_BACKEND=console
```

## Użycie

```powershell
.\build\Release\youtube-downloader.exe --url "https://youtu.be/ID" --format mp3 --bitrate 192k --output downloads
```

Obsługiwane formaty: `mp3`, `m4a`, `aac`, `opus`, `flac`, `wav`.

Domyślnie pobierane jest audio. Opcja `--video` pobiera wideo i zapisuje je jako
MP4 z kodekiem HEVC/H.265 (`hevc_nvenc`, a gdy NVENC jest niedostępny — programowo
`libx265`) oraz audio AAC. Parametr `--resolution` przyjmuje `best`, `2160p`,
`1440p`, `1080p`, `720p` lub `480p`; domyślnie wybierana jest najwyższa dostępna
rozdzielczość. Dla wskazanego limitu wybierana jest najwyższa dostępna rozdzielczość
nieprzekraczająca limitu; gdy brak takiej, używana jest najniższa dostępna.

```powershell
.\build\Release\youtube-downloader.exe --video --resolution 1080p --url "https://youtu.be/ID" --output downloads
```

W trybie `local` aplikacja używa yt-dlp do pobrania i złączenia strumieni przed
konwersją. W trybach `direct` i `invidious` rozdzielczość jest wybierana z
dostępnych formatów danego źródła.

Domyślna instancja Invidious to `https://yewtu.be`. Można ją zmienić:

```powershell
.\build\Release\youtube-downloader.exe --url "URL" --format opus --bitrate 160k --instance "https://INVIDIOUS_INSTANCE"
```

## Tryb lokalny bez serwera pośredniczącego

W trybie lokalnym aplikacja uruchamia `yt-dlp` i `ffmpeg` znajdujące się obok
wykonywalnego pliku albo w `PATH`:

```powershell
.\build\Release\youtube-downloader.exe --mode local --url "https://youtu.be/ID" --format mp3 --bitrate 192k --output downloads
```

Ścieżki narzędzi można podać jawnie:

```powershell
.\build\Release\youtube-downloader.exe --mode local --yt-dlp "C:\Tools\yt-dlp.exe" --ffmpeg "C:\Tools\ffmpeg.exe" --url "https://youtu.be/ID"
```

Aby zbudować przenośny katalog z narzędziami, wskaż folder zawierający
`yt-dlp.exe`, `ffmpeg.exe` i `ffprobe.exe`:

```powershell
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DYTDL_TOOLS_DIR="C:\Tools\youtube-downloader"
cmake --build build --config Release
```

CMake skopiuje narzędzia obok `youtube-downloader.exe`.

Pobieraj tylko treści, do których masz prawa lub które są dostępne publicznie.
