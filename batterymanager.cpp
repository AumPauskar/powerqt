#include "batterymanager.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextStream>
#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>
#include <cmath>

namespace {
int countCpuList(const QString &cpuList)
{
    int count = 0;
    for (const QString &part : cpuList.split(',', Qt::SkipEmptyParts)) {
        const QStringList range = part.trimmed().split('-');
        bool firstOk = false;
        const int first = range.value(0).toInt(&firstOk);
        if (!firstOk) {
            continue;
        }
        if (range.size() == 1) {
            ++count;
            continue;
        }
        bool lastOk = false;
        const int last = range.value(1).toInt(&lastOk);
        if (lastOk && last >= first) {
            count += last - first + 1;
        }
    }
    return count;
}

int readCpuListCount(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return -1;
    }
    return countCpuList(QTextStream(&file).readLine().trimmed());
}
}

BatteryManager::BatteryManager()
{
    // Sensible defaults based on standard Linux power supply paths
    batteryLevelPath = "/sys/class/power_supply/BAT1/capacity";
    batteryStatusPath = "/sys/class/power_supply/BAT1/status";
    batteryThresholdPath = "/sys/class/power_supply/BAT1/charge_control_end_threshold";

    if (!QFile::exists(batteryLevelPath) && QFile::exists("/sys/class/power_supply/BAT0/capacity")) {
        batteryLevelPath = "/sys/class/power_supply/BAT0/capacity";
        batteryStatusPath = "/sys/class/power_supply/BAT0/status";
        batteryThresholdPath = "/sys/class/power_supply/BAT0/charge_control_end_threshold";
    }

    loadConfig();
}

QString BatteryManager::systemStateFilePath()
{
    return QStringLiteral("/var/lib/powerqt/config.json");
}

bool BatteryManager::isValidSysfsThresholdPath(const QString &path)
{
    static const QRegularExpression sysfsPattern(
        QStringLiteral("^/sys/class/power_supply/[A-Za-z0-9_.-]+/charge_control_(end|start)_threshold$"));
    if (!sysfsPattern.match(path).hasMatch()) {
        return false;
    }

    const QFileInfo info(path);
    if (!info.exists()) {
        return false;
    }

    const QString canonical = info.canonicalFilePath();
    return canonical.startsWith(QStringLiteral("/sys/devices/"));
}

QString BatteryManager::userConfigFilePath() const
{
    const QString configDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    if (configDir.isEmpty()) {
        return QStringLiteral("config.json");
    }
    return configDir + QStringLiteral("/config.json");
}

bool BatteryManager::loadConfig(const QString &filePath)
{
    QStringList candidatePaths;
    if (!filePath.isEmpty()) {
        candidatePaths << filePath;
    } else {
        candidatePaths << QStringLiteral("config.json")
                       << QCoreApplication::applicationDirPath() + QStringLiteral("/config.json")
                       << QCoreApplication::applicationDirPath() + QStringLiteral("/../config.json")
                       << userConfigFilePath()
                       << systemStateFilePath()
                       << QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("powerqt/config.json"))
                       << QStringLiteral("/usr/share/powerqt/config.json")
                       << QStringLiteral("config/battery.json");
    }

    for (const QString &path : candidatePaths) {
        if (path.isEmpty()) {
            continue;
        }
        QFile file(path);
        if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QByteArray data = file.readAll();
            file.close();

            const QJsonDocument document = QJsonDocument::fromJson(data);
            if (document.isObject()) {
                const QJsonObject object = document.object();

                const QString level = object.value(QStringLiteral("batteryLevel")).toString();
                if (!level.isEmpty()) {
                    batteryLevelPath = level;
                }
                const QString status = object.value(QStringLiteral("batteryStatus")).toString();
                if (!status.isEmpty()) {
                    batteryStatusPath = status;
                }
                const QString thresholdPath = object.value(QStringLiteral("batteryThreshold")).toString();
                if (!thresholdPath.isEmpty()) {
                    batteryThresholdPath = thresholdPath;
                }
                if (object.contains(QStringLiteral("chargeThreshold"))) {
                    const int threshold = object.value(QStringLiteral("chargeThreshold")).toInt(-1);
                    if (threshold >= 1 && threshold <= 100) {
                        savedChargeThreshold = threshold;
                    }
                }
                configFilePath = QFileInfo(file).absoluteFilePath();
                return true;
            }
        }
    }
    return false;
}

bool BatteryManager::saveConfig(const QString &filePath)
{
    QString targetPath = filePath.isEmpty() ? configFilePath : filePath;
    const QString systemPath = systemStateFilePath();
    if (filePath.isEmpty()) {
        const bool isSystemOrReadOnly = targetPath.isEmpty()
            || targetPath == systemPath
            || targetPath.startsWith(QStringLiteral("/usr/"))
            || (QFileInfo::exists(targetPath) && !QFileInfo(targetPath).isWritable());
        if (isSystemOrReadOnly) {
            targetPath = userConfigFilePath();
        }
    }

    const QFileInfo targetInfo(targetPath);
    if (!QDir().mkpath(targetInfo.absolutePath())) {
        qDebug() << "Failed to create config directory:" << targetInfo.absolutePath();
        return false;
    }

    QFile file(targetPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        qDebug() << "Failed to open config file for writing:" << file.errorString();
        return false;
    }

    QJsonObject object;
    object[QStringLiteral("batteryLevel")] = batteryLevelPath;
    object[QStringLiteral("batteryStatus")] = batteryStatusPath;
    object[QStringLiteral("batteryThreshold")] = batteryThresholdPath;
    if (savedChargeThreshold >= 1 && savedChargeThreshold <= 100) {
        object[QStringLiteral("chargeThreshold")] = savedChargeThreshold;
    }

    QJsonDocument doc(object);
    file.write(doc.toJson(QJsonDocument::Indented));
    file.close();

    configFilePath = QFileInfo(file).absoluteFilePath();

    if (filePath.isEmpty()) {
        saveSystemState(savedChargeThreshold);
    }
    return true;
}

void BatteryManager::setPaths(const QString &levelPath, const QString &statusPath, const QString &thresholdPath)
{
    batteryLevelPath = levelPath;
    batteryStatusPath = statusPath;
    batteryThresholdPath = thresholdPath;
}

void BatteryManager::setBatteryDirectory(const QString &batteryDir)
{
    QString base = batteryDir;
    if (base.endsWith('/')) {
        base.chop(1);
    }
    batteryLevelPath = base + "/capacity";
    batteryStatusPath = base + "/status";
    batteryThresholdPath = base + "/charge_control_end_threshold";
}

QStringList BatteryManager::detectBatteries()
{
    QStringList batteries;
    QDir dir("/sys/class/power_supply");
    if (!dir.exists()) {
        return batteries;
    }

    const QFileInfoList entries = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo &info : entries) {
        // Check "type" file
        QFile typeFile(info.absoluteFilePath() + "/type");
        if (typeFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QString type = QTextStream(&typeFile).readLine().trimmed();
            if (type.compare("Battery", Qt::CaseInsensitive) == 0) {
                batteries << info.absoluteFilePath();
                continue;
            }
        }
        if (info.fileName().startsWith("BAT", Qt::CaseInsensitive)) {
            batteries << info.absoluteFilePath();
        }
    }
    return batteries;
}

int BatteryManager::batteryLevel() const
{
    QFile file(batteryLevelPath);

    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return -1;
    }

    QTextStream stream(&file);

    return stream.readLine().trimmed().toInt();
}

QString BatteryManager::batteryStatus() const
{
    QFile file(batteryStatusPath);

    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString();
    }

    QTextStream stream(&file);

    return stream.readLine().trimmed();
}

int BatteryManager::chargeThreshold() const
{
    QFile file(batteryThresholdPath);

    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return -1;
    }

    QTextStream stream(&file);
    bool ok = false;
    int threshold = stream.readLine().trimmed().toInt(&ok);
    return ok ? threshold : -1;
}

double BatteryManager::powerConsumptionWatts() const
{
    double watts = 0.0;
    bool foundPowerReading = false;

    const QFileInfoList batteries = QDir("/sys/class/power_supply").entryInfoList(
        QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo &battery : batteries) {
        QFile typeFile(battery.absoluteFilePath() + "/type");
        if (typeFile.open(QIODevice::ReadOnly | QIODevice::Text)
            && QTextStream(&typeFile).readLine().trimmed().compare("Battery", Qt::CaseInsensitive) != 0) {
            continue;
        }

        QFile statusFile(battery.absoluteFilePath() + "/status");
        if (statusFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QString status = QTextStream(&statusFile).readLine().trimmed();
            if (status.compare("Charging", Qt::CaseInsensitive) == 0
                || status.compare("Full", Qt::CaseInsensitive) == 0) {
                continue;
            }
        }

        QFile powerFile(battery.absoluteFilePath() + "/power_now");
        bool ok = false;
        qint64 microwatts = 0;
        if (powerFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            microwatts = QTextStream(&powerFile).readLine().trimmed().toLongLong(&ok);
        }

        if (!ok) {
            QFile currentFile(battery.absoluteFilePath() + "/current_now");
            QFile voltageFile(battery.absoluteFilePath() + "/voltage_now");
            bool currentOk = false;
            bool voltageOk = false;
            qint64 microamps = 0;
            qint64 microvolts = 0;
            if (currentFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
                microamps = QTextStream(&currentFile).readLine().trimmed().toLongLong(&currentOk);
            }
            if (voltageFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
                microvolts = QTextStream(&voltageFile).readLine().trimmed().toLongLong(&voltageOk);
            }
            if (currentOk && voltageOk) {
                watts += (std::abs(static_cast<double>(microamps))
                          * std::abs(static_cast<double>(microvolts))) / 1'000'000'000'000.0;
                foundPowerReading = true;
            }
        } else {
            watts += std::abs(static_cast<double>(microwatts)) / 1'000'000.0;
            foundPowerReading = true;
        }
    }

    return foundPowerReading ? watts : -1.0;
}

QString BatteryManager::fanSpeed() const
{
    QStringList readings;
    const QDir hwmonRoot("/sys/class/hwmon");
    const QFileInfoList controllers = hwmonRoot.entryInfoList(
        QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);

    for (const QFileInfo &controller : controllers) {
        const QDir controllerDir(controller.absoluteFilePath());
        const QFileInfoList fanFiles = controllerDir.entryInfoList(
            {"fan*_input"}, QDir::Files | QDir::System, QDir::Name);
        for (const QFileInfo &fanFile : fanFiles) {
            QFile file(fanFile.absoluteFilePath());
            if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
                continue;
            }

            bool ok = false;
            const int rpm = QTextStream(&file).readLine().trimmed().toInt(&ok);
            if (ok) {
                readings.append(QString("Fan %1: %2 RPM").arg(readings.size() + 1).arg(rpm));
            }
        }
    }

    return readings.join("\n");
}

QString BatteryManager::cpuClockSpeed() const
{
    const int activeCpus = activeCpuCount();
    double totalKilohertz = 0.0;
    int readings = 0;

    for (int cpu = 0; cpu < activeCpus; ++cpu) {
        QFile file(QString("/sys/devices/system/cpu/cpu%1/cpufreq/scaling_cur_freq").arg(cpu));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            continue;
        }
        bool ok = false;
        const double kilohertz = QTextStream(&file).readLine().trimmed().toDouble(&ok);
        if (ok) {
            totalKilohertz += kilohertz;
            ++readings;
        }
    }

    if (readings == 0) {
        return "CPU Clock: Unavailable";
    }

    const double gigahertz = totalKilohertz / readings / 1'000'000.0;
    return QString("CPU Clock: %1 GHz").arg(gigahertz, 0, 'f', 2);
}

int BatteryManager::activeCpuCount() const
{
    const int count = readCpuListCount("/sys/devices/system/cpu/online");
    return count >= 0 ? count : QThread::idealThreadCount();
}

int BatteryManager::parkedCpuCount() const
{
    const int count = readCpuListCount("/sys/devices/system/cpu/offline");
    return count >= 0 ? count : 0;
}

bool BatteryManager::writeThresholdDirect(const QString &path, int threshold) const
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Unbuffered)) {
        return false;
    }

    const QByteArray payload = QByteArray::number(threshold) + '\n';
    const qint64 written = file.write(payload);
    file.flush();
    const QFileDevice::FileError writeError = file.error();
    file.close();

    return written == payload.size() && writeError == QFileDevice::NoError;
}

bool BatteryManager::saveSystemState(int threshold) const
{
    const QString statePath = systemStateFilePath();
    const QFileInfo stateInfo(statePath);
    if (!stateInfo.exists() && !QFileInfo::exists(stateInfo.absolutePath())) {
        return false;
    }

    QFile file(statePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        return false;
    }

    QJsonObject object;
    object[QStringLiteral("batteryLevel")] = batteryLevelPath;
    object[QStringLiteral("batteryStatus")] = batteryStatusPath;
    object[QStringLiteral("batteryThreshold")] = batteryThresholdPath;
    if (threshold >= 1 && threshold <= 100) {
        object[QStringLiteral("chargeThreshold")] = threshold;
    }

    const QByteArray json = QJsonDocument(object).toJson(QJsonDocument::Indented);
    const qint64 written = file.write(json);
    file.close();
    return written == json.size();
}

bool BatteryManager::setChargeThreshold(int threshold)
{
    if (threshold < 1 || threshold > 100) {
        qWarning() << "Invalid charge threshold:" << threshold;
        return false;
    }

    // 1. Try direct write (succeeds if udev rule is configured or app has write permissions)
    if (writeThresholdDirect(batteryThresholdPath, threshold)) {
        savedChargeThreshold = threshold;
        saveConfig();
        saveSystemState(threshold);
        return true;
    }

    qDebug() << "Direct write failed, attempting pkexec fallback...";

    // 2. Fallback to pkexec to elevate privileges via Polkit GUI dialog,
    //    persisting both the sysfs threshold and the boot-time state file in one prompt.
    QJsonObject stateObject;
    stateObject[QStringLiteral("batteryLevel")] = batteryLevelPath;
    stateObject[QStringLiteral("batteryStatus")] = batteryStatusPath;
    stateObject[QStringLiteral("batteryThreshold")] = batteryThresholdPath;
    stateObject[QStringLiteral("chargeThreshold")] = threshold;
    const QString stateJson = QString::fromUtf8(QJsonDocument(stateObject).toJson(QJsonDocument::Indented));

    const QString statePath = systemStateFilePath();
    const QString stateDir = QFileInfo(statePath).absolutePath();

    QProcess process;
    process.start(QStringLiteral("pkexec"), QStringList()
        << QStringLiteral("sh")
        << QStringLiteral("-c")
        << QStringLiteral("printf '%s\\n' \"$1\" > \"$2\" && mkdir -p \"$3\" && printf '%s' \"$4\" > \"$5\"")
        << QStringLiteral("powerqt-pkexec")
        << QString::number(threshold)
        << batteryThresholdPath
        << stateDir
        << stateJson
        << statePath);
    process.waitForFinished();

    if (process.exitCode() == 0) {
        qDebug() << "Threshold successfully updated via pkexec";
        savedChargeThreshold = threshold;
        saveConfig();
        return true;
    }

    qDebug() << "pkexec failed with exit code:" << process.exitCode();
    return false;
}

bool BatteryManager::applySavedThreshold()
{
    if (savedChargeThreshold < 1 || savedChargeThreshold > 100) {
        // Check system-wide state explicitly in case a different config without chargeThreshold was loaded first
        loadConfig(systemStateFilePath());
    }

    if (savedChargeThreshold < 1 || savedChargeThreshold > 100) {
        qInfo() << "No saved charge threshold configured; skipping.";
        return true;
    }

    QString targetPath = batteryThresholdPath;
    if (!isValidSysfsThresholdPath(targetPath)) {
        qWarning() << "Configured threshold path is not a valid sysfs node:" << targetPath;
        return false;
    }

    if (writeThresholdDirect(targetPath, savedChargeThreshold)) {
        qInfo() << "Applied saved charge threshold" << savedChargeThreshold << "to" << targetPath;
        return true;
    }

    qWarning() << "Failed to apply saved charge threshold" << savedChargeThreshold << "to" << targetPath;
    return false;
}
