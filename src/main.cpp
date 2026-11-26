#include "mainwindow.h"
#include "uploader.h"

#include <QApplication>
#include <QCommandLineParser>

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QApplication::setOrganizationName("wsjtx-qrz");
    QApplication::setApplicationName("wsjtx-qrz");
    QApplication::setApplicationVersion(APP_VERSION);
    QApplication::setDesktopFileName("wsjtx-qrz");
    QApplication::setQuitOnLastWindowClosed(false);

    QCommandLineParser p;
    p.setApplicationDescription("Upload WSJT-X logged QSOs (UDP) to the QRZ.com logbook");
    p.addHelpOption();
    p.addVersionOption();
    QCommandLineOption show("show", "Show the window even if 'start hidden' is set");
    p.addOption(show);
    p.process(app);

    Uploader up;
    MainWindow w(&up);
    if (p.isSet(show) || !w.startHidden() || !QSystemTrayIcon::isSystemTrayAvailable()) w.show();
    return app.exec();
}
