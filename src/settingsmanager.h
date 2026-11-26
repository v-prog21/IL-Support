#pragma once

#include <QSettings>
#include <QString>

class SettingsManager {
public:
    static SettingsManager& instance();

    /// Папка с файлом фишек на общем/локальном диске.
    QString tipsPath() const;
    void setTipsPath(const QString& path);

    QString mdbPath() const;
    void setMdbPath(const QString& path);

    /// Локальный кэш приборов (SQLite). По умолчанию — в AppData,
    /// чтобы база не конфликтовала при работе нескольких копий приложения.
    QString devicesDbPath() const;

private:
    SettingsManager();

    mutable QSettings m_settings;
};
