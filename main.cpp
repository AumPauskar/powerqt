#include "batterymanager.h"
#include "mainwindow.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>

namespace {
void configureParser(QCommandLineParser &parser)
{
    parser.setApplicationDescription(QStringLiteral("PowerQt battery charge threshold manager"));
    parser.addHelpOption();
    parser.addOption(QCommandLineOption(
        QStringLiteral("apply"),
        QStringLiteral("Apply the previously saved battery charge threshold and exit.")));
    parser.addOption(QCommandLineOption(
        QStringLiteral("config"),
        QStringLiteral("Path to configuration file."),
        QStringLiteral("path")));
}
}

int main(int argc, char *argv[])
{
    bool headlessMode = false;
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == QStringLiteral("--apply")
            || arg == QStringLiteral("--help")
            || arg == QStringLiteral("-h")) {
            headlessMode = true;
            break;
        }
    }

    if (headlessMode) {
        QCoreApplication app(argc, argv);
        QCoreApplication::setApplicationName(QStringLiteral("powerqt"));

        QCommandLineParser parser;
        configureParser(parser);
        parser.process(app);

        BatteryManager manager;
        const QString configPath = parser.value(QStringLiteral("config"));
        if (!configPath.isEmpty()) {
            manager.loadConfig(configPath);
        }
        return manager.applySavedThreshold() ? 0 : 1;
    }

    QApplication a(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("powerqt"));

    QCommandLineParser parser;
    configureParser(parser);
    parser.process(a);

    MainWindow w(nullptr, parser.value(QStringLiteral("config")));
    w.show();
    return QApplication::exec();
}
