#ifndef LINKS_H
#define LINKS_H

#include <bb/system/InvokeManager>
#include <bb/system/InvokeRequest>
#include <QObject>
#include <QString>

#include "UiLog.h"

// The music.youtube.com links other apps open with BBMusic (the bar's com.zsavajji.bbmusic.open
// target), handed to main.qml as they came: assets/links.js reads them.
class Links : public QObject
{
    Q_OBJECT
public:
    explicit Links(QObject *parent = 0)
        : QObject(parent)
        , m_invoke(new bb::system::InvokeManager(this))
    {
        connect(m_invoke, SIGNAL(invoked(const bb::system::InvokeRequest&)),
                this, SLOT(onInvoked(const bb::system::InvokeRequest&)));
    }

signals:
    void opened(QString url);

private slots:
    void onInvoked(const bb::system::InvokeRequest &request)
    {
        if (request.target() != QLatin1String("com.zsavajji.bbmusic.open"))
            return;
        const QString url = request.uri().toString();
        uiLog("link: " + url);
        emit opened(url);
    }

private:
    bb::system::InvokeManager *m_invoke;
};

#endif
