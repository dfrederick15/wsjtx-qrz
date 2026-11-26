#pragma once
#include <QDateTime>
#include <QHostAddress>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPair>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QUdpSocket>

using Endpoint = QPair<QHostAddress, quint16>;

struct Stats {
    quint64 packets = 0, bytes = 0, bad = 0, forwarded = 0;
    quint64 heartbeat = 0, status = 0, decode = 0, qsoLogged = 0, loggedAdif = 0, other = 0;
    quint64 uploaded = 0, duplicates = 0, failures = 0, rejected = 0, dry = 0;
    QDateTime lastPacket, lastUpload;
    QSet<QString> clients;
    QString lastError;
};

class Uploader : public QObject {
    Q_OBJECT
public:
    explicit Uploader(QObject *parent = nullptr);

    bool listen(const QHostAddress &addr, quint16 port, QString *err);
    bool listening() const { return sock_.state() == QAbstractSocket::BoundState; }
    QString listenAddress() const;
    void setForwards(const QList<Endpoint> &f) { forwards_ = f; }
    void setKey(const QString &k);
    void setRetrySecs(int s) { retry_.setInterval(qMax(30, s) * 1000); }
    void setDryRun(bool d) { dryRun_ = d; }
    void setPaused(bool p);
    bool paused() const { return paused_; }

    const Stats &stats() const { return st_; }
    int pending() const { return queue_.size(); }
    void resetStats();

    static QString stateDir();
    static QString field(const QString &rec, const QString &name);

public slots:
    void retryNow();

signals:
    void changed();
    void qso(const QString &call, const QString &band, const QString &mode, const QString &result, bool ok);
    void log(const QString &line);

private:
    void readPending();
    void handle(const QByteArray &pkt);
    void enqueue(const QString &rec);
    void pump();
    void onReply(class QNetworkReply *r);
    void save();
    void load();
    void fail(const QString &why);

    QUdpSocket sock_;
    QNetworkAccessManager net_;
    QTimer retry_;
    QList<Endpoint> forwards_;
    QStringList queue_;
    QString key_;
    bool busy_ = false, paused_ = false, dryRun_ = false, blocked_ = false;
    Stats st_;
};
