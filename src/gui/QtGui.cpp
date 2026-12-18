#include "gui/Gui.hpp"

#ifdef YTDL_GUI_QT
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QTextEdit>
#include <QVBoxLayout>

#include <functional>
#include <memory>

namespace ytdl::gui {

namespace {

struct GuiWidgets {
    QLineEdit* url = nullptr;
    QCheckBox* audio = nullptr;
    QCheckBox* video = nullptr;
    QComboBox* mode = nullptr;
    QComboBox* video_format = nullptr;
    QComboBox* resolution = nullptr;
    QComboBox* audio_codec = nullptr;
    QComboBox* audio_bitrate = nullptr;
    QTextEdit* log = nullptr;
    QPushButton* start = nullptr;
};

void add_browse_button(QHBoxLayout* layout, QLineEdit* field,
                       const std::function<QString()> browse) {
    auto* button = new QPushButton("Wybierz...");
    layout->addWidget(field);
    layout->addWidget(button);
    QObject::connect(button, &QPushButton::clicked, field, [field, browse] {
        const QString path = browse();
        if (!path.isEmpty()) field->setText(path);
    });
}

QString codec_format(QComboBox* combo) {
    return combo->currentText().toLower();
}

} // namespace

int run() {
    int argc = 1;
    char app_name[] = "youtube-downloader";
    char* argv[] = {app_name};
    QApplication app(argc, argv);
    app.setApplicationName("Youtube Downloader");

    QSettings settings("YoutubeDownloader", "YoutubeDownloader");
    GuiWidgets w;

    auto* window = new QWidget;
    window->setWindowTitle("Youtube Downloader");
    window->resize(760, 500);
    auto* main_layout = new QVBoxLayout(window);

    auto* sources = new QGroupBox("Źródło i pobieranie");
    auto* source_layout = new QFormLayout(sources);

    w.url = new QLineEdit;
    w.url->setPlaceholderText("https://www.youtube.com/watch?v=...");
    source_layout->addRow("YouTube URL:", w.url);

    w.mode = new QComboBox;
    w.mode->addItem("Direct", "direct");
    w.mode->addItem("Local (yt-dlp)", "local");
    w.mode->addItem("Invidious", "invidious");
    w.mode->setCurrentIndex(0);
    source_layout->addRow("Tryb:", w.mode);

    auto* top_row = new QHBoxLayout;
    w.audio = new QCheckBox("Audio");
    w.video = new QCheckBox("Wideo");
    w.audio->setChecked(true);
    top_row->addWidget(w.audio);
    top_row->addWidget(w.video);
    top_row->addStretch();
    auto* settings_button = new QPushButton("⚙");
    settings_button->setToolTip("Konfiguracja");
    settings_button->setFixedWidth(42);
    top_row->addWidget(settings_button);
    source_layout->addRow("Pobierz:", top_row);

    auto* formats = new QGroupBox("Formaty i jakość");
    auto* format_layout = new QFormLayout(formats);
    w.video_format = new QComboBox;
    w.video_format->addItems({"MP4"});
    w.resolution = new QComboBox;
    w.resolution->addItems({"best", "2160p", "1440p", "1080p", "720p", "480p"});
    w.resolution->setCurrentText("1080p");
    format_layout->addRow("Format wideo:", w.video_format);
    format_layout->addRow("Rozdzielczość:", w.resolution);

    w.audio_codec = new QComboBox;
    w.audio_codec->addItems({"MP3", "M4A", "AAC", "Opus", "FLAC", "WAV"});
    w.audio_bitrate = new QComboBox;
    w.audio_bitrate->addItems({"320k", "256k", "192k", "128k", "96k", "64k"});
    w.audio_bitrate->setCurrentText("192k");
    format_layout->addRow("Kodek/format audio:", w.audio_codec);
    format_layout->addRow("Jakość audio:", w.audio_bitrate);

    w.log = new QTextEdit;
    w.log->setReadOnly(true);
    w.start = new QPushButton("Pobierz");
    w.start->setDefault(true);

    main_layout->addWidget(sources);
    main_layout->addWidget(formats);
    main_layout->addWidget(w.log);
    main_layout->addWidget(w.start);

    QObject::connect(settings_button, &QPushButton::clicked, window, [&settings, window] {
        QDialog dialog(window);
        dialog.setWindowTitle("Konfiguracja");
        dialog.resize(620, 340);
        auto* layout = new QFormLayout(&dialog);

        auto* output = new QLineEdit(settings.value("paths/output", "downloads").toString());
        auto* output_layout = new QHBoxLayout;
        add_browse_button(output_layout, output, [&dialog] {
            return QFileDialog::getExistingDirectory(&dialog, "Katalog pobierania");
        });
        layout->addRow("Folder pobierania:", output_layout);

        auto* ffmpeg = new QLineEdit(settings.value("paths/ffmpeg", "").toString());
        auto* ffmpeg_layout = new QHBoxLayout;
        add_browse_button(ffmpeg_layout, ffmpeg, [&dialog] {
            return QFileDialog::getOpenFileName(&dialog, "FFmpeg", "", "Wykonywalne (*.exe);;Wszystkie (*)");
        });
        layout->addRow("FFmpeg:", ffmpeg_layout);

        auto* yt_dlp = new QLineEdit(settings.value("paths/yt-dlp", "").toString());
        auto* yt_layout = new QHBoxLayout;
        add_browse_button(yt_layout, yt_dlp, [&dialog] {
            return QFileDialog::getOpenFileName(&dialog, "yt-dlp", "", "Wykonywalne (*.exe);;Wszystkie (*)");
        });
        layout->addRow("yt-dlp:", yt_layout);

        auto* cookies = new QLineEdit(settings.value("paths/cookies", "").toString());
        auto* cookies_layout = new QHBoxLayout;
        add_browse_button(cookies_layout, cookies, [&dialog] {
            return QFileDialog::getOpenFileName(&dialog, "Plik cookies", "", "Cookies (*.txt);;Wszystkie (*)");
        });
        layout->addRow("Cookies:", cookies_layout);

        auto* instance = new QLineEdit(settings.value("paths/instance", "https://yewtu.be").toString());
        layout->addRow("Instancja Invidious:", instance);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        layout->addRow(buttons);
        QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

        if (dialog.exec() == QDialog::Accepted) {
            settings.setValue("paths/output", output->text());
            settings.setValue("paths/ffmpeg", ffmpeg->text());
            settings.setValue("paths/yt-dlp", yt_dlp->text());
            settings.setValue("paths/cookies", cookies->text());
            settings.setValue("paths/instance", instance->text());
        }
    });

    QObject::connect(w.start, &QPushButton::clicked, window, [&w, &settings, window] {
        if (w.url->text().trimmed().isEmpty()) {
            QMessageBox::warning(window, "Brak URL", "Podaj adres YouTube.");
            return;
        }
        if (!w.audio->isChecked() && !w.video->isChecked()) {
            QMessageBox::warning(window, "Brak typu", "Zaznacz audio, wideo lub oba.");
            return;
        }

        QStringList jobs;
        if (w.audio->isChecked()) jobs.append("audio");
        if (w.video->isChecked()) jobs.append("video");

        w.start->setEnabled(false);
        w.log->clear();
        auto* process = new QProcess(window);
        process->setProcessChannelMode(QProcess::MergedChannels);

        auto remaining = std::make_shared<QStringList>(jobs);
        auto errors = std::make_shared<QStringList>();
        auto run_next = std::make_shared<std::function<void()>>();
        *run_next = [process, &w, &settings, window, remaining, errors, run_next] {
            if (remaining->isEmpty()) {
                w.start->setEnabled(true);
                if (errors->isEmpty()) QMessageBox::information(window, "Gotowe", "Pobieranie zakonczone.");
                else QMessageBox::critical(window, "Blad", errors->join("\n"));
                return;
            }

            const QString job = remaining->takeFirst();
            QStringList args;
            args << "--mode" << w.mode->currentData().toString()
                 << "--url" << w.url->text().trimmed()
                 << "--output" << settings.value("paths/output", "downloads").toString();

            const QString ffmpeg = settings.value("paths/ffmpeg", "").toString();
            const QString yt_dlp = settings.value("paths/yt-dlp", "").toString();
            const QString cookies = settings.value("paths/cookies", "").toString();
            const QString instance = settings.value("paths/instance", "https://yewtu.be").toString();
            if (!ffmpeg.isEmpty()) args << "--ffmpeg" << ffmpeg;
            if (!yt_dlp.isEmpty()) args << "--yt-dlp" << yt_dlp;
            if (!cookies.isEmpty()) args << "--cookies" << cookies;
            if (w.mode->currentData().toString() == "invidious") {
                args << "--instance" << instance;
            }

            if (job == "video") {
                args << "--video" << "--resolution" << w.resolution->currentText()
                     << "--bitrate" << w.audio_bitrate->currentText();
            } else {
                args << "--format" << codec_format(w.audio_codec)
                     << "--bitrate" << w.audio_bitrate->currentText();
            }

            w.log->append(QString("\n> ") + job.toUpper() + "\n");
            process->disconnect();
            QObject::connect(process, &QProcess::readyReadStandardOutput, w.log, [process, &w] {
                w.log->append(QString::fromUtf8(process->readAllStandardOutput()));
            });
            process->start(QCoreApplication::applicationFilePath(), args);
            QObject::connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                             window, [process, remaining, errors, run_next](int exitCode, QProcess::ExitStatus) {
                if (exitCode != 0) errors->append(QString("Zadanie zakonczone bledem (kod %1)").arg(exitCode));
                (*run_next)();
            });
        };
        (*run_next)();
    });

    window->show();
    return app.exec();
}

} // namespace ytdl::gui

#else
namespace ytdl::gui {
int run() { return 1; }
}
#endif
