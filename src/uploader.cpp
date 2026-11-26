#include "uploader.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrl>

namespace {
constexpr quint32 kMagic = 0xADBCCBDA;
const char *kApi = "https://logbook.qrz.com/api";

QString readQString(QDataStream &in) {
    quint32 n;
    in >> n;
    if (n == 0xFFFFFFFF || in.status() != QDataStream::Ok) return {};
    QByteArray b(int(n), Qt::Uninitialized);
    if (in.readRawData(b.data(), int(n)) != int(n)) return {};
    return QString::fromUtf8(b);
}

QStringList splitRecords(const QString &adif) {
    QString body = adif;
    int eoh = body.indexOf(QLatin1String("<eoh>"), 0, Qt::CaseInsensitive);
    if (eoh >= 0) body = body.mid(eoh + 5);
    QStringList out;
    for (const QString &r : body.split(QRegularExpression("<eor>", QRegularExpression::CaseInsensitiveOption))) {
        QString t = r.trimmed();
        if (!t.isEmpty()) out << t + " <eor>";
    }
    return out;
}

QString pendingPath() { return Uploader::stateDir() + "/pending.adi"; }
}  // namespace

Uploader::Uploader(QObject *parent) : QObject(parent) {
    connect(&sock_, &QUdpSocket::readyRead, this, &Uploader::readPending);
    connect(&net_, &QNetworkAccessManager::finished, this, &Uploader::onReply);
    retry_.setInterval(300 * 1000);
    connect(&retry_, &QTimer::timeout, this, &Uploader::retryNow);
    retry_.start();
    load();
}

QString Uploader::stateDir() { return QDir::homePath() + "/.local/state/wsjtx-qrz"; }

QString Uploader::field(const QString &rec, const QString &name) {
    QRegularExpression re("<" + name + ":(\\d+)[^>]*>", QRegularExpression::CaseInsensitiveOption);
    auto m = re.match(rec);
    if (!m.hasMatch()) return {};
    return rec.mid(m.capturedEnd(), m.captured(1).toInt()).trimmed();
}

bool Uploader::listen(const QHostAddress &addr, quint16 port, QString *err) {
    sock_.close();
    if (!sock_.bind(addr, port, QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)) {
        if (err) *err = sock_.errorString();
        st_.lastError = "UDP bind failed: " + sock_.errorString();
        emit log(st_.lastError);
        emit changed();
        return false;
    }
    emit log("Listening on " + listenAddress());
    emit changed();
    return true;
}

QString Uploader::listenAddress() const {
    return listening() ? QString("%1:%2").arg(sock_.localAddress().toString()).arg(sock_.localPort()) : QString();
}

void Uploader::setKey(const QString &k) {
    if (k == key_) return;
    key_ = k.trimmed();
    blocked_ = false;  // new key: try again
    pump();
}

void Uploader::setPaused(bool p) {
    paused_ = p;
    emit log(p ? "Uploads paused" : "Uploads resumed");
    emit changed();
    if (!p) pump();
}

void Uploader::resetStats() {
    Stats s;
    s.lastError = st_.lastError;
    st_ = s;
    emit changed();
}

void Uploader::retryNow() {
    blocked_ = false;
    pump();
}

void Uploader::readPending() {
    while (sock_.hasPendingDatagrams()) {
        QByteArray pkt(int(sock_.pendingDatagramSize()), Qt::Uninitialized);
        sock_.readDatagram(pkt.data(), pkt.size());
        for (const auto &f : forwards_)
            if (sock_.writeDatagram(pkt, f.first, f.second) >= 0) ++st_.forwarded;
        handle(pkt);
    }
    emit changed();
}

void Uploader::handle(const QByteArray &pkt) {
    ++st_.packets;
    st_.bytes += pkt.size();
    st_.lastPacket = QDateTime::currentDateTime();

    QDataStream in(pkt);
    in.setByteOrder(QDataStream::BigEndian);
    quint32 magic, schema, type;
    in >> magic >> schema >> type;
    if (in.status() != QDataStream::Ok || magic != kMagic) { ++st_.bad; return; }
    QString id = readQString(in);
    if (!id.isEmpty()) st_.clients.insert(id);

    switch (type) {
    case 0: ++st_.heartbeat; break;
    case 1: ++st_.status; break;
    case 2: ++st_.decode; break;
    case 5: ++st_.qsoLogged; break;
    case 12: {
        ++st_.loggedAdif;
        const QString adif = readQString(in);
        for (const QString &rec : splitRecords(adif)) {
            const QString call = field(rec, "call"), band = field(rec, "band"), mode = field(rec, "mode");
            emit log(QString("[%1] logged %2 %3 %4").arg(id, call, band, mode));
            if (dryRun_) {
                ++st_.dry;
                emit log("  dry run: " + rec);
                emit qso(call, band, mode, "dry run", true);
            } else {
                enqueue(rec);
            }
        }
        break;
    }
    default: ++st_.other;
    }
}

void Uploader::enqueue(const QString &rec) {
    queue_ << rec;
    save();
    pump();
}

void Uploader::pump() {
    if (busy_ || paused_ || blocked_ || queue_.isEmpty()) { emit changed(); return; }
    if (key_.isEmpty()) {
        st_.lastError = "No QRZ API key set";
        emit changed();
        return;
    }
    busy_ = true;
    QNetworkRequest req{QUrl(kApi)};
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    req.setHeader(QNetworkRequest::UserAgentHeader, "wsjtx-qrz/" APP_VERSION);
    req.setTransferTimeout(20000);
    QByteArray body = "KEY=" + QUrl::toPercentEncoding(key_) + "&ACTION=INSERT&ADIF=" +
                      QUrl::toPercentEncoding(queue_.first());
    net_.post(req, body);
}

void Uploader::fail(const QString &why) {
    ++st_.failures;
    st_.lastError = why;
    blocked_ = true;  // wait for retry timer / manual retry / key change
    const QString &rec = queue_.first();
    emit log("  upload failed (" + why + "), " + QString::number(queue_.size()) + " pending");
    emit qso(field(rec, "call"), field(rec, "band"), field(rec, "mode"), "pending: " + why, false);
}

void Uploader::onReply(QNetworkReply *r) {
    r->deleteLater();
    busy_ = false;
    if (queue_.isEmpty()) return;
    const QString rec = queue_.first();
    const QString call = field(rec, "call"), band = field(rec, "band"), mode = field(rec, "mode");

    if (r->error() != QNetworkReply::NoError) {
        fail(r->errorString());
        emit changed();
        return;
    }
    QHash<QString, QString> f;
    const QString resp = QString::fromUtf8(r->readAll());
    for (const QString &kv : resp.split('&')) {
        int eq = kv.indexOf('=');
        if (eq > 0) f[kv.left(eq)] = QUrl::fromPercentEncoding(kv.mid(eq + 1).toUtf8());
    }
    const QString res = f.value("RESULT"), reason = f.value("REASON");
    st_.lastUpload = QDateTime::currentDateTime();

    bool done = false;
    if (res == "OK" || res == "REPLACE") {
        ++st_.uploaded;
        st_.lastError.clear();
        emit log("  QRZ " + res + " logid=" + f.value("LOGID"));
        emit qso(call, band, mode, "uploaded", true);
        done = true;
    } else if (reason.contains("duplicate", Qt::CaseInsensitive)) {
        ++st_.duplicates;
        emit log("  QRZ duplicate: " + reason);
        emit qso(call, band, mode, "duplicate", true);
        done = true;
    } else if (res == "AUTH" || reason.contains("api key", Qt::CaseInsensitive) || res.isEmpty()) {
        fail(res == "AUTH" || !reason.isEmpty() ? "auth: " + reason : "bad response: " + resp.left(120));
    } else {
        // Hard reject: keep for manual review rather than retrying forever.
        ++st_.rejected;
        st_.lastError = "rejected: " + reason;
        QDir().mkpath(stateDir());
        QFile rej(stateDir() + "/rejected.adi");
        if (rej.open(QIODevice::Append | QIODevice::Text)) rej.write(("# " + reason + "\n" + rec + "\n").toUtf8());
        emit log("  QRZ " + res + ": " + reason + " -> rejected.adi");
        emit qso(call, band, mode, "rejected: " + reason, false);
        done = true;
    }
    if (done) {
        queue_.removeFirst();
        save();
    }
    pump();
}

void Uploader::save() {
    QDir().mkpath(stateDir());
    if (queue_.isEmpty()) { QFile::remove(pendingPath()); return; }
    QSaveFile f(pendingPath());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return;
    f.write((queue_.join('\n') + '\n').toUtf8());
    f.commit();
}

void Uploader::load() {
    QFile f(pendingPath());
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return;
    queue_ = splitRecords(QString::fromUtf8(f.readAll()));
    if (!queue_.isEmpty()) emit log(QString("Loaded %1 pending QSO(s)").arg(queue_.size()));
}
