#pragma once

#include <QHash>
#include <QObject>
#include <QString>

// Short built-in cues, synthesized rather than shipped: a rising chime when a
// tag is converted, a single tone for tags that need nothing (or items not in
// an inventory's report), a short tick for each item found in an inventory,
// and a low double buzz for failures and problem items. A custom .wav file can
// replace the chime or the buzz.
class Sounds : public QObject {
    Q_OBJECT

public:
    explicit Sounds(QObject *parent = nullptr);

    // kind: "success", "notice", "tick" or "error"
    void play(const QString &kind, const QString &file = {});
    static QByteArray wave(const QString &kind);

private:
    QString cachedFile(const QString &kind);

    QHash<QString, QByteArray> m_waves;
    QString m_playing; // a custom file's path, kept alive while it plays
    bool m_muted = false;
};
