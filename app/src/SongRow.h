#ifndef SONGROW_H
#define SONGROW_H

#include <bb/cascades/Container>
#include <bb/cascades/CustomControl>
#include <bb/cascades/ImageView>
#include <bb/cascades/Label>
#include <bb/cascades/ListItemListener>
#include <QString>
#include <QVariant>

// A song's row for the pages' ListItemComponents, laid out as StandardListItem is (measured on the Q10,
// 2026-12-03: the cover square at the left edge, the title, the offline icon and the status on one line, the
// description under them, in the system's sizes). It replaces SongRow.qml: the tree is built once, in the
// constructor, and the setters write to its controls, with no bindings. It draws its own divider (the
// stock one measured 2 px of #262626) and the press tint. The page keeps its contextActions on it.
class SongRow : public bb::cascades::CustomControl, public bb::cascades::ListItemListener
{
    Q_OBJECT
    Q_PROPERTY(QString title READ title WRITE setTitle NOTIFY titleChanged)
    Q_PROPERTY(QString description READ description WRITE setDescription NOTIFY descriptionChanged)
    Q_PROPERTY(QString status READ status WRITE setStatus NOTIFY statusChanged)
    // A QUrl or a string: "asset:///...", "file:///..." or a bare path.
    Q_PROPERTY(QVariant imageSource READ imageSource WRITE setImageSource NOTIFY imageSourceChanged)
    Q_PROPERTY(bool offline READ offline WRITE setOffline NOTIFY offlineChanged)
    // A bb::cascades::TextFormat::Type, of the three texts.
    Q_PROPERTY(int textFormat READ textFormat WRITE setTextFormat NOTIFY textFormatChanged)
    // false: no cover, the text starts at the left edge (an album's own tracks).
    Q_PROPERTY(bool imageShown READ imageShown WRITE setImageShown NOTIFY imageShownChanged)
public:
    SongRow(bb::cascades::Container *parent = 0);

    QString title() const { return m_title; }
    QString description() const { return m_description; }
    QString status() const { return m_status; }
    QVariant imageSource() const { return m_source; }
    bool offline() const { return m_offline; }
    int textFormat() const { return m_format; }
    bool imageShown() const { return m_imageShown; }

    void setTitle(const QString &title);
    void setDescription(const QString &description);
    void setStatus(const QString &status);
    void setImageSource(const QVariant &source);
    void setOffline(bool offline);
    void setTextFormat(int format);
    void setImageShown(bool shown);

    // ListItemListener: a press tints the row; selection isn't used.
    void select(bool selected);
    void activate(bool activated);
    void reset(bool selected, bool activated);

signals:
    void titleChanged();
    void descriptionChanged();
    void statusChanged();
    void imageSourceChanged();
    void offlineChanged();
    void textFormatChanged();
    void imageShownChanged();

private slots:
    void size();

private:
    void paintBackground();

    QString m_title;
    QString m_description;
    QString m_status;
    QVariant m_source;
    bool m_offline;
    int m_format;
    bool m_imageShown;
    bool m_pressed;
    bool m_sized; // size() has run with a valid ui()

    bb::cascades::Container *m_content; // carries the press colour; the divider is outside it
    bb::cascades::ImageView *m_cover;
    bb::cascades::Container *m_column;
    bb::cascades::Label *m_titleLabel;
    bb::cascades::ImageView *m_offlineIcon;
    bb::cascades::Label *m_statusLabel;
    bb::cascades::Label *m_descriptionLabel;
};

#endif
