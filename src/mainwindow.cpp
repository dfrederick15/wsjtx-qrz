#include "mainwindow.h"
#include "uploader.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTabWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace {
QString ago(const QDateTime &t) {
    if (!t.isValid()) return "never";
    qint64 s = t.secsTo(QDateTime::currentDateTime());
    QString rel = s < 60 ? QString("%1 s").arg(s) : s < 3600 ? QString("%1 min").arg(s / 60) : QString("%1 h").arg(s / 3600);
    return t.toString("HH:mm:ss") + "  (" + rel + " ago)";
}
QLabel *val(QWidget *p) {
    auto *l = new QLabel("-", p);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return l;
}
}  // namespace

MainWindow::MainWindow(Uploader *up, QWidget *parent) : QMainWindow(parent), up_(up) {
    setWindowTitle("WSJT-X → QRZ Uploader");
    buildUi();
    buildTray();
    connect(up_, &Uploader::changed, this, &MainWindow::refresh);
    connect(up_, &Uploader::log, this, &MainWindow::appendLog);
    connect(up_, &Uploader::qso, this, &MainWindow::addQso);
    loadSettings();
    applySettings();
    if (up_->pending()) appendLog(QString("%1 QSO(s) pending from previous run").arg(up_->pending()));
    auto *t = new QTimer(this);
    connect(t, &QTimer::timeout, this, &MainWindow::refresh);
    t->start(1000);
    refresh();
    resize(640, 560);
}

QString MainWindow::keyPath() { return QDir::homePath() + "/.config/qrz/logbook.key"; }
QString MainWindow::autostartPath() { return QDir::homePath() + "/.config/autostart/wsjtx-qrz.desktop"; }

void MainWindow::buildUi() {
    auto *tabs = new QTabWidget(this);
    setCentralWidget(tabs);

    // --- Status tab
    auto *status = new QWidget;
    auto *sv = new QVBoxLayout(status);
    auto *row = new QHBoxLayout;

    auto *udp = new QGroupBox("WSJT-X UDP");
    auto *uf = new QFormLayout(udp);
    uf->addRow("Listening:", sListen_ = val(udp));
    uf->addRow("Packets:", sPackets_ = val(udp));
    uf->addRow("By type:", sTypes_ = val(udp));
    uf->addRow("Clients:", sClients_ = val(udp));
    uf->addRow("Forwarded:", sForwarded_ = val(udp));
    uf->addRow("Last packet:", sLastPkt_ = val(udp));
    sTypes_->setWordWrap(true);

    auto *qrz = new QGroupBox("QRZ Logbook");
    auto *qf = new QFormLayout(qrz);
    qf->addRow("Uploaded:", sUploaded_ = val(qrz));
    qf->addRow("Duplicates:", sDup_ = val(qrz));
    qf->addRow("Pending:", sPending_ = val(qrz));
    qf->addRow("Failed tries:", sFail_ = val(qrz));
    qf->addRow("Rejected:", sRejected_ = val(qrz));
    qf->addRow("Last upload:", sLastUp_ = val(qrz));
    qf->addRow("Last error:", sError_ = val(qrz));
    sError_->setWordWrap(true);

    row->addWidget(udp, 1);
    row->addWidget(qrz, 1);
    sv->addLayout(row);

    qsos_ = new QTreeWidget;
    qsos_->setHeaderLabels({"Time", "Call", "Band", "Mode", "Result"});
    qsos_->setRootIsDecorated(false);
    qsos_->header()->setStretchLastSection(true);
    sv->addWidget(new QLabel("Recent QSOs"));
    sv->addWidget(qsos_, 1);

    auto *btns = new QHBoxLayout;
    auto *retry = new QPushButton("Retry pending");
    auto *pause = new QPushButton("Pause uploads");
    pause->setCheckable(true);
    auto *reset = new QPushButton("Reset stats");
    auto *folder = new QPushButton("Open spool folder");
    btns->addWidget(retry);
    btns->addWidget(pause);
    btns->addWidget(reset);
    btns->addStretch();
    btns->addWidget(folder);
    sv->addLayout(btns);
    connect(retry, &QPushButton::clicked, up_, &Uploader::retryNow);
    connect(pause, &QPushButton::toggled, up_, &Uploader::setPaused);
    connect(up_, &Uploader::changed, pause, [this, pause] {
        QSignalBlocker b(pause);
        pause->setChecked(up_->paused());
    });
    connect(reset, &QPushButton::clicked, this, [this] { up_->resetStats(); qsos_->clear(); });
    connect(folder, &QPushButton::clicked, this, [] {
        QDir().mkpath(Uploader::stateDir());
        QDesktopServices::openUrl(QUrl::fromLocalFile(Uploader::stateDir()));
    });
    tabs->addTab(status, "Status");

    // --- Settings tab
    auto *set = new QWidget;
    auto *sf = new QFormLayout(set);
    eKey_ = new QLineEdit;
    eKey_->setEchoMode(QLineEdit::Password);
    auto *show = eKey_->addAction(QIcon::fromTheme("view-visible"), QLineEdit::TrailingPosition);
    show->setCheckable(true);
    show->setToolTip("Show key");
    connect(show, &QAction::toggled, this, [this](bool on) { eKey_->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password); });
    sf->addRow("QRZ logbook API key:", eKey_);
    sf->addRow("", new QLabel("<small>Stored in ~/.config/qrz/logbook.key (shared with qrz-logbook-fetch)</small>"));
    eHost_ = new QLineEdit;
    sf->addRow("Listen address:", eHost_);
    ePort_ = new QSpinBox;
    ePort_->setRange(1, 65535);
    sf->addRow("Listen port:", ePort_);
    eForwards_ = new QLineEdit;
    eForwards_->setPlaceholderText("e.g. 127.0.0.1:2238, 127.0.0.1:2239");
    sf->addRow("Forward packets to:", eForwards_);
    sf->addRow("", new QLabel("<small>Relays every WSJT-X packet (for GridTracker, JTAlert, …)</small>"));
    eRetry_ = new QSpinBox;
    eRetry_->setRange(30, 86400);
    eRetry_->setSuffix(" s");
    sf->addRow("Retry interval:", eRetry_);
    sf->addRow("", eDry_ = new QCheckBox("Dry run (decode only, don't upload)"));
    sf->addRow("", eHidden_ = new QCheckBox("Start hidden in tray"));
    sf->addRow("", eAutostart_ = new QCheckBox("Start on login"));
    auto *apply = new QPushButton("Apply");
    auto *ab = new QHBoxLayout;
    ab->addStretch();
    ab->addWidget(apply);
    sf->addRow(ab);
    connect(apply, &QPushButton::clicked, this, &MainWindow::applySettings);
    tabs->addTab(set, "Settings");

    // --- Log tab
    log_ = new QPlainTextEdit;
    log_->setReadOnly(true);
    log_->setMaximumBlockCount(2000);
    log_->setFont(QFont("monospace"));
    tabs->addTab(log_, "Log");
}

QIcon MainWindow::makeIcon(const QColor &c) {
    QIcon icon;
    for (int sz : {16, 22, 32, 48, 64}) {
        QPixmap pm(sz, sz);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(c);
        p.setPen(QPen(c.darker(160), qMax(1.0, sz / 16.0)));
        p.drawEllipse(QRectF(1, 1, sz - 2, sz - 2));
        QFont f = p.font();
        f.setBold(true);
        f.setPixelSize(int(sz * 0.62));
        p.setFont(f);
        p.setPen(Qt::white);
        p.drawText(pm.rect(), Qt::AlignCenter, "Q");
        p.end();
        icon.addPixmap(pm);
    }
    return icon;
}

void MainWindow::buildTray() {
    tray_ = new QSystemTrayIcon(makeIcon(Qt::gray), this);
    auto *menu = new QMenu(this);
    menu->addAction("Show / hide", this, &MainWindow::toggleWindow);
    menu->addAction("Retry pending", up_, &Uploader::retryNow);
    pauseAct_ = menu->addAction("Pause uploads");
    pauseAct_->setCheckable(true);
    connect(pauseAct_, &QAction::toggled, up_, &Uploader::setPaused);
    menu->addSeparator();
    menu->addAction("Quit", this, [this] { quitting_ = true; qApp->quit(); });
    tray_->setContextMenu(menu);
    connect(tray_, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) {
        if (r == QSystemTrayIcon::Trigger) toggleWindow();
    });
    setWindowIcon(makeIcon(QColor(0x2e, 0x7d, 0x32)));
    tray_->show();
}

void MainWindow::toggleWindow() {
    if (isVisible() && !isMinimized()) {
        hide();
    } else {
        showNormal();
        raise();
        activateWindow();
    }
}

void MainWindow::closeEvent(QCloseEvent *e) {
    if (!quitting_ && tray_ && tray_->isVisible()) {
        hide();
        if (!trayHintShown_) {
            tray_->showMessage("WSJT-X QRZ Uploader", "Still running in the tray. Right-click the icon to quit.",
                               QSystemTrayIcon::Information, 3000);
            trayHintShown_ = true;
        }
        e->ignore();
        return;
    }
    e->accept();
}

bool MainWindow::startHidden() const { return eHidden_->isChecked(); }

void MainWindow::loadSettings() {
    QSettings s;
    eHost_->setText(s.value("listen/host", "127.0.0.1").toString());
    ePort_->setValue(s.value("listen/port", 2237).toInt());
    eForwards_->setText(s.value("forwards", "").toString());
    eRetry_->setValue(s.value("retrySecs", 300).toInt());
    eDry_->setChecked(s.value("dryRun", false).toBool());
    eHidden_->setChecked(s.value("startHidden", true).toBool());
    eAutostart_->setChecked(QFile::exists(autostartPath()));
    QFile k(keyPath());
    if (k.open(QIODevice::ReadOnly)) eKey_->setText(QString::fromUtf8(k.readAll()).trimmed());
}

void MainWindow::applySettings() {
    // forwards
    QList<Endpoint> fw;
    QStringList bad;
    for (QString item : eForwards_->text().split(',', Qt::SkipEmptyParts)) {
        item = item.trimmed();
        int c = item.lastIndexOf(':');
        QHostAddress a(c > 0 ? item.left(c) : QString());
        bool ok = false;
        uint port = item.mid(c + 1).toUInt(&ok);
        if (c <= 0 || a.isNull() || !ok || port == 0 || port > 65535) bad << item;
        else fw << Endpoint(a, quint16(port));
    }
    QHostAddress host(eHost_->text().trimmed());
    if (host.isNull()) bad << eHost_->text();
    if (!bad.isEmpty()) {
        QMessageBox::warning(this, "Invalid settings", "Not a valid IP address / host:port:\n" + bad.join('\n'));
        return;
    }
    for (const auto &f : fw)
        if (f.second == ePort_->value() && (f.first == host || (f.first.isLoopback() && host.isLoopback()) || host == QHostAddress::AnyIPv4)) {
            QMessageBox::warning(this, "Invalid settings", "A forward target can't be the listen port (loop).");
            return;
        }

    QSettings s;
    s.setValue("listen/host", host.toString());
    s.setValue("listen/port", ePort_->value());
    s.setValue("forwards", eForwards_->text().trimmed());
    s.setValue("retrySecs", eRetry_->value());
    s.setValue("dryRun", eDry_->isChecked());
    s.setValue("startHidden", eHidden_->isChecked());

    // key file (0600), only rewrite if changed
    const QString key = eKey_->text().trimmed();
    QFile kf(keyPath());
    QString old;
    if (kf.open(QIODevice::ReadOnly)) { old = QString::fromUtf8(kf.readAll()).trimmed(); kf.close(); }
    if (key != old) {
        QDir().mkpath(QFileInfo(keyPath()).path());
        QFile::setPermissions(QFileInfo(keyPath()).path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        if (kf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            kf.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
            kf.write((key + "\n").toUtf8());
            kf.close();
        }
    }

    // autostart
    if (eAutostart_->isChecked()) {
        QDir().mkpath(QFileInfo(autostartPath()).path());
        QFile a(autostartPath());
        if (a.open(QIODevice::WriteOnly | QIODevice::Truncate))
            a.write(QString("[Desktop Entry]\nType=Application\nName=WSJT-X QRZ Uploader\nExec=%1\n"
                            "Icon=network-transmit\nX-GNOME-Autostart-enabled=true\n")
                        .arg(QApplication::applicationFilePath())
                        .toUtf8());
    } else {
        QFile::remove(autostartPath());
    }

    up_->setForwards(fw);
    up_->setRetrySecs(eRetry_->value());
    up_->setDryRun(eDry_->isChecked());
    up_->setKey(key);
    const QString want = QString("%1:%2").arg(host.toString()).arg(ePort_->value());
    if (up_->listenAddress() != want) {
        QString err;
        if (!up_->listen(host, quint16(ePort_->value()), &err) && isVisible())
            QMessageBox::warning(this, "UDP", "Can't listen on " + want + ":\n" + err);
    }
    refresh();
}

void MainWindow::refresh() {
    const Stats &st = up_->stats();
    sListen_->setText(up_->listening() ? up_->listenAddress() : "<b style='color:#c62828'>not listening</b>");
    sPackets_->setText(QString("%1  (%2 KiB, %3 invalid)").arg(st.packets).arg(st.bytes / 1024.0, 0, 'f', 1).arg(st.bad));
    sTypes_->setText(QString("heartbeat %1 · status %2 · decode %3\nQSO %4 · ADIF %5 · other %6")
                         .arg(st.heartbeat).arg(st.status).arg(st.decode).arg(st.qsoLogged).arg(st.loggedAdif).arg(st.other));
    QStringList cl(st.clients.begin(), st.clients.end());
    cl.sort();
    sClients_->setText(cl.isEmpty() ? "none" : cl.join(", "));
    sForwarded_->setText(QString::number(st.forwarded));
    sLastPkt_->setText(ago(st.lastPacket));
    sUploaded_->setText(QString::number(st.uploaded) + (st.dry ? QString("  (+%1 dry run)").arg(st.dry) : ""));
    sDup_->setText(QString::number(st.duplicates));
    sPending_->setText(up_->pending() ? QString("<b style='color:#ef6c00'>%1</b>").arg(up_->pending()) : "0");
    sFail_->setText(QString::number(st.failures));
    sRejected_->setText(st.rejected ? QString("<b style='color:#c62828'>%1</b>  (see rejected.adi)").arg(st.rejected) : "0");
    sLastUp_->setText(ago(st.lastUpload));
    sError_->setText(st.lastError.isEmpty() ? "none" : st.lastError.toHtmlEscaped());

    if (pauseAct_) {
        QSignalBlocker b(pauseAct_);
        pauseAct_->setChecked(up_->paused());
    }

    // tray: red = not listening / pending with error, orange = pending or paused, green = ok
    QColor c(0x2e, 0x7d, 0x32);
    QString state = "OK";
    if (!up_->listening()) { c = QColor(0xc6, 0x28, 0x28); state = "not listening"; }
    else if (up_->pending() && !st.lastError.isEmpty()) { c = QColor(0xc6, 0x28, 0x28); state = st.lastError; }
    else if (up_->paused()) { c = QColor(0xef, 0x6c, 0x00); state = "paused"; }
    else if (up_->pending()) { c = QColor(0xef, 0x6c, 0x00); state = "uploading"; }
    if (c != lastColor_) { tray_->setIcon(makeIcon(c)); lastColor_ = c; }
    tray_->setToolTip(QString("WSJT-X → QRZ: %1\nUploaded %2 · dup %3 · pending %4\nUDP packets %5")
                          .arg(state).arg(st.uploaded).arg(st.duplicates).arg(up_->pending()).arg(st.packets));
}

void MainWindow::addQso(const QString &call, const QString &band, const QString &mode, const QString &result, bool ok) {
    auto *it = new QTreeWidgetItem({QDateTime::currentDateTime().toString("HH:mm:ss"), call, band, mode, result});
    if (!ok) it->setForeground(4, QColor(0xc6, 0x28, 0x28));
    qsos_->insertTopLevelItem(0, it);
    while (qsos_->topLevelItemCount() > 200) delete qsos_->takeTopLevelItem(200);
    if (tray_ && result == "uploaded")
        tray_->showMessage("QSO uploaded to QRZ", QString("%1  %2 %3").arg(call, band, mode), QSystemTrayIcon::NoIcon, 2500);
    else if (tray_ && !ok)
        tray_->showMessage("QRZ upload problem", QString("%1: %2").arg(call, result), QSystemTrayIcon::Warning, 5000);
}

void MainWindow::appendLog(const QString &line) {
    qInfo().noquote() << line;
    log_->appendPlainText(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss  ") + line);
}
