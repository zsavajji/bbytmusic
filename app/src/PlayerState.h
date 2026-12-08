#ifndef PLAYERSTATE_H
#define PLAYERSTATE_H

#include <QElapsedTimer>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantMap>

// What QML shows of the player, kept current from the engine's state, track, position, queue and
// error events and the status reply. Between position events (about 1 s apart) it advances the
// position itself while playing, so a scrubber moves smoothly.
class PlayerState : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(bool playing READ playing NOTIFY changed)
    // True when there is something to show in the mini-player.
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    Q_PROPERTY(int index READ index NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString artist READ artist NOTIFY changed)
    Q_PROPERTY(QString album READ album NOTIFY changed)
    Q_PROPERTY(int positionMs READ positionMs NOTIFY positionChanged)
    Q_PROPERTY(int durationMs READ durationMs NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(int queueLength READ queueLength NOTIFY changed)
    // "off", "all" or "one".
    Q_PROPERTY(QString repeat READ repeat NOTIFY changed)
    // The shuffle mode.
    Q_PROPERTY(bool shuffle READ shuffle NOTIFY changed)
    // The equalizer's preset: "off", "bass_boost", ...
    Q_PROPERTY(QString eq READ eq NOTIFY changed)
    // The current track as the engine gave it (docs/protocol.md, Item): id, album_id, thumb, ...
    Q_PROPERTY(QVariantMap track READ track NOTIFY changed)
    Q_PROPERTY(QString thumb READ thumb NOTIFY changed)
    // The current track is downloaded (whole in the song cache): the engine's `offline` ids, kept
    // up by its `download` events. offlineChanged() also tells a page to look at its rows again.
    Q_PROPERTY(bool offline READ offline NOTIFY offlineChanged)
public:
    explicit PlayerState(QObject *parent = 0);

    QString state() const { return m_state; }
    bool playing() const { return m_state == "playing"; }
    bool loaded() const { return !m_title.isEmpty() && (m_state != "stopped" || m_queueLength > 0); }
    int index() const { return m_index; }
    QString title() const { return m_title; }
    QString artist() const { return m_artist; }
    QString album() const { return m_album; }
    int positionMs() const { return m_positionMs; }
    int durationMs() const { return m_durationMs; }
    QString error() const { return m_error; }
    int queueLength() const { return m_queueLength; }
    QString repeat() const { return m_repeat; }
    QString eq() const { return m_eq; }
    bool shuffle() const { return m_shuffle; }
    QVariantMap track() const { return m_track; }
    QString thumb() const { return m_track.value("thumb").toString(); }

    bool offline() const { return m_offline.contains(m_track.value("id").toString()); }

    // Whether the track is downloaded; setOffline() replaces the set with the engine's `offline` ids.
    Q_INVOKABLE bool isOffline(const QString &id) const { return m_offline.contains(id); }
    // Whether the track is a download of its own (a song downloaded alone, so it can be removed alone).
    Q_INVOKABLE bool isOwnOffline(const QString &id) const { return m_own.contains(id); }
    Q_INVOKABLE void setOffline(const QVariantList &ids, const QVariantList &own);

    // The system's media volume, 0..100, the one the volume keys move; -1 when it cannot be read.
    Q_INVOKABLE double volume() const;
    Q_INVOKABLE void setVolume(double percent);

    // 215000 -> "3:35", 3725000 -> "1:02:05".
    Q_INVOKABLE QString fmt(int ms) const;

public slots:
    void onEvent(QString name, QVariantMap fields);

signals:
    void changed();
    void positionChanged();
    // The set of downloaded tracks grew or was replaced, or the current track's mark changed.
    void offlineChanged();
    // An "error" event: a track could not be played.
    void errorOccurred(QString message);

private slots:
    void tick();

private:
    void setTrack(const QVariantMap &track);
    void setPosition(const QVariantMap &fields);
    void syncOffline();

    QString m_state;
    int m_index;
    QString m_title, m_artist, m_album, m_error, m_repeat, m_eq;
    QVariantMap m_track;
    bool m_shuffle;
    QSet<QString> m_offline;
    QSet<QString> m_own;    // of those, the songs that are a download of their own
    bool m_offlineNow;      // what offline() was when offlineChanged() last went out
    int m_positionMs, m_durationMs, m_queueLength;
    QTimer m_tick;
    QElapsedTimer m_clock;
};

#endif
