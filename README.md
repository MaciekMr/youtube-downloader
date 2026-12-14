# YouTube Audio Downloader (C++)

Aplikacja CLI pobierająca strumień audio przez publiczne API Invidious albo lokalnie przez `yt-dlp`. Tryb lokalny nie korzysta z żadnego serwera pośredniczącego.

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

## Użycie

```powershell
.\build\Release\youtube-downloader.exe --url "https://youtu.be/ID" --format mp3 --bitrate 192k --output downloads
```

Obsługiwane formaty: `mp3`, `m4a`, `aac`, `opus`, `flac`, `wav`.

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
