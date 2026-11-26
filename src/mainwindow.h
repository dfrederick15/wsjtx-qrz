#pragma once
#include <QMainWindow>
#include <QSystemTrayIcon>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;
class QTreeWidget;
class QAction;
class Uploader;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(Uploader *up, QWidget *parent = nullptr);
    bool startHidden() const;

protected:
    void closeEvent(QCloseEvent *e) override;

private:
    void buildUi();
    void buildTray();
    void loadSettings();
    void applySettings();
    void refresh();
    void addQso(const QString &call, const QString &band, const QString &mode, const QString &result, bool ok);
    void appendLog(const QString &line);
    void toggleWindow();
    static QIcon makeIcon(const QColor &c);
    static QString keyPath();
    static QString autostartPath();

    Uploader *up_;
    QSystemTrayIcon *tray_ = nullptr;
    QAction *pauseAct_ = nullptr;
    QColor lastColor_;
    bool quitting_ = false, trayHintShown_ = false;

    // stats
    QLabel *sListen_, *sPackets_, *sTypes_, *sClients_, *sLastPkt_, *sForwarded_;
    QLabel *sUploaded_, *sDup_, *sPending_, *sFail_, *sRejected_, *sLastUp_, *sError_;
    QTreeWidget *qsos_;
    QPlainTextEdit *log_;

    // settings
    QLineEdit *eKey_, *eHost_, *eForwards_;
    QSpinBox *ePort_, *eRetry_;
    QCheckBox *eDry_, *eHidden_, *eAutostart_;
};
