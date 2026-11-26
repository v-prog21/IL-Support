#include "settingsmanager.h"

#include <QDir>
#include <QStandardPaths>

SettingsManager& SettingsManager::instance()
{
    static SettingsManager manager;
    return manager;
}

SettingsManager::SettingsManager()
    : m_settings(QStringLiteral("BugTracker"), QStringLiteral("BugTrackerApp"))
{
    // Настройки прежней версии приложения (SupportIL) не должны теряться:
    // переносим из них путь к MDB, если в основной ветке он ещё не задан.
    QSettings legacy(QStringLiteral("SupportIL"), QStringLiteral("SupportILApp"));
    if (!m_settings.contains(QStringLiteral("paths/mdb"))
        && legacy.contains(QStringLiteral("paths/mdb"))) {
        m_settings.setValue(QStringLiteral("paths/mdb"),
                            legacy.value(QStringLiteral("paths/mdb")));
    }
}

QString SettingsManager::tipsPath() const
{
    return m_settings.value(QStringLiteral("paths/tips")).toString().trimmed();
}

void SettingsManager::setTipsPath(const QString& path)
{
    m_settings.setValue(QStringLiteral("paths/tips"), path.trimmed());
}

QString SettingsManager::mdbPath() const
{
    return m_settings.value(QStringLiteral("paths/mdb")).toString();
}

void SettingsManager::setMdbPath(const QString& path)
{
    m_settings.setValue(QStringLiteral("paths/mdb"), path);
}

QString SettingsManager::devicesDbPath() const
{
    // Кэш приборов всегда хранится на локальном компьютере: чтение с общего
    // диска было основной причиной подвисаний окна «Приборы».
    const QString overridePath = qEnvironmentVariable("SUPPORTIL_DEVICES_DB");
    if (!overridePath.trimmed().isEmpty())
        return overridePath;

    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (dir.isEmpty())
        dir = QDir::homePath() + QStringLiteral("/SupportIL");
    QDir().mkpath(dir);
    return dir + QStringLiteral("/devices.db");
}
