#ifndef BATTERYMANAGER_H
#define BATTERYMANAGER_H

#include <QString>

class BatteryManager
{
public:
    BatteryManager();

    int batteryLevel() const;
    QString batteryStatus() const;
    int chargeThreshold() const;
    double powerConsumptionWatts() const;
    QString fanSpeed() const;
    QString cpuClockSpeed() const;
    int activeCpuCount() const;
    int parkedCpuCount() const;

    bool setChargeThreshold(int threshold);
    bool applySavedThreshold();

    QString getBatteryLevelPath() const { return batteryLevelPath; }
    QString getBatteryStatusPath() const { return batteryStatusPath; }
    QString getBatteryThresholdPath() const { return batteryThresholdPath; }
    QString getConfigFilePath() const { return configFilePath; }
    int getSavedChargeThreshold() const { return savedChargeThreshold; }

    void setPaths(const QString &levelPath, const QString &statusPath, const QString &thresholdPath);
    void setBatteryDirectory(const QString &batteryDir);
    bool saveConfig(const QString &filePath = QString());
    bool loadConfig(const QString &filePath = QString());

    static QStringList detectBatteries();
    static QString systemStateFilePath();
    static bool isValidSysfsThresholdPath(const QString &path);

private:
    bool writeThresholdDirect(const QString &path, int threshold) const;
    bool saveSystemState(int threshold) const;
    QString userConfigFilePath() const;

    QString batteryLevelPath;
    QString batteryStatusPath;
    QString batteryThresholdPath;
    QString configFilePath;
    int savedChargeThreshold = -1;
};

#endif // BATTERYMANAGER_H
