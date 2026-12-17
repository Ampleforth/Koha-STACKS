#include "sounds.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QtEndian>
#include <cmath>

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#endif

namespace {

constexpr int SampleRate = 22050;
constexpr double Pi = 3.14159265358979323846;

struct Note {
    double frequency; // 0 for a rest
    double seconds;
    double overtone;  // share of the odd harmonics, for a buzz
};

QByteArray synthesize(const QList<Note> &notes) {
    QByteArray samples;
    for (const Note &note : notes) {
        const int count = int(note.seconds * SampleRate);
        for (int i = 0; i < count; ++i) {
            const double t = double(i) / SampleRate;
            double value = 0;
            if (note.frequency > 0) {
                const double attack = qMin(1.0, t / 0.006);
                const double release = qMin(1.0, (note.seconds - t) / 0.03);
                const double decay = std::exp(-3.0 * t / note.seconds);
                const double phase = 2 * Pi * note.frequency * t;
                value = std::sin(phase) + 0.25 * std::sin(2 * phase)
                        + note.overtone * (std::sin(3 * phase) / 3 + std::sin(5 * phase) / 5);
                value *= 0.42 * attack * release * decay;
            }
            const qint16 sample = qint16(qBound(-1.0, value, 1.0) * 32000);
            char bytes[2];
            qToLittleEndian(sample, bytes);
            samples.append(bytes, 2);
        }
    }
    QByteArray wav;
    auto u32 = [&](quint32 v) { char b[4]; qToLittleEndian(v, b); wav.append(b, 4); };
    auto u16 = [&](quint16 v) { char b[2]; qToLittleEndian(v, b); wav.append(b, 2); };
    wav.append("RIFF");
    u32(quint32(36 + samples.size()));
    wav.append("WAVEfmt ");
    u32(16);
    u16(1);                 // PCM
    u16(1);                 // mono
    u32(SampleRate);
    u32(SampleRate * 2);    // byte rate
    u16(2);                 // block align
    u16(16);                // bits per sample
    wav.append("data");
    u32(quint32(samples.size()));
    wav.append(samples);
    return wav;
}

} // namespace

Sounds::Sounds(QObject *parent)
    : QObject(parent), m_muted(qEnvironmentVariableIsSet("TAGMAGIC_MUTE") || qEnvironmentVariableIsSet("OMARCHY_LOOK_SCREENSHOT")) {}

QByteArray Sounds::wave(const QString &kind) {
    if (kind == u"success")
        return synthesize({{880.0, 0.11, 0}, {0, 0.02, 0}, {1318.5, 0.26, 0}});
    if (kind == u"notice")
        return synthesize({{659.3, 0.16, 0}});
    if (kind == u"tick")
        return synthesize({{1568.0, 0.045, 0}});
    return synthesize({{196.0, 0.17, 0.8}, {0, 0.07, 0}, {196.0, 0.26, 0.8}});
}

QString Sounds::cachedFile(const QString &kind) {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    const QString path = QDir(dir).filePath(kind + ".wav");
    if (!QFileInfo::exists(path)) {
        QDir().mkpath(dir);
        QFile file(path);
        if (file.open(QIODevice::WriteOnly))
            file.write(m_waves.value(kind));
    }
    return path;
}

void Sounds::play(const QString &kind, const QString &file) {
    if (m_muted)
        return;
    const bool custom = !file.isEmpty() && QFileInfo::exists(file);
    if (!custom && !m_waves.contains(kind))
        m_waves.insert(kind, wave(kind));
#if defined(Q_OS_WIN)
    if (custom) {
        m_playing = QDir::toNativeSeparators(file);
        PlaySoundW(reinterpret_cast<LPCWSTR>(m_playing.utf16()), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
    } else {
        // SND_MEMORY plays from the buffer, which stays alive in m_waves.
        PlaySoundW(reinterpret_cast<LPCWSTR>(m_waves[kind].constData()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
    }
#else
    const QString path = custom ? file : cachedFile(kind);
    for (const QString &player : {QStringLiteral("pw-play"), QStringLiteral("paplay"), QStringLiteral("aplay")}) {
        if (!QStandardPaths::findExecutable(player).isEmpty()) {
            QStringList args{path};
            if (player == u"aplay")
                args.prepend(QStringLiteral("-q"));
            QProcess::startDetached(player, args);
            return;
        }
    }
#endif
}
