#pragma once

#include <QList>
#include <QSqlDatabase>
#include <QString>

struct DeviceTest {
    QString orgReg;
    QString numDoc;
    QString beginDate;   // ISO yyyy-MM-dd (если удалось распознать)
    QString endDate;
    QString vriId;       // идентификатор карточки ФГИС «Аршин» (если известен)
    QString source;      // "mdb" — из MDB (единственный источник данных)
};

struct Device {
    QString id;
    QString name;
    QString regNum;
    QString factoryNum;
    QString inventoryNum; // info3 из ATT_DOP_INFO
    QString facIds;
    QString siErr;
    QString dopFld3;

    int noTest = 0;
    bool active = true;

    QString latestBegin;
    QString latestEnd;
    int testCount = 0;

    // Состояние проверки в ФГИС «Аршин».
    QString fgisCheckedAt;   // когда последний раз проверяли прибор
    QString fgisUpdateAt;    // когда найдена новая поверка (синий индикатор)
    bool fgisHasUpdate = false;
    QString fgisVriId;       // карточка новой поверки
    QString fgisNewBegin;
    QString fgisNewEnd;
    QString fgisNewDoc;
    QString fgisNewOrg;
};

struct DeviceImportResult {
    bool ok = false;
    int devices = 0;
    int persons = 0;
    QString error;
};

/// Локальный кэш приборов (SQLite). Источник данных — MDB (ATT_DEVICE*).
/// База хранится отдельно от отчётов, поэтому доступна даже без MDB-файла.
class DeviceRepository {
public:
    explicit DeviceRepository(QString dbPath);
    ~DeviceRepository();

    DeviceRepository(const DeviceRepository&) = delete;
    DeviceRepository& operator=(const DeviceRepository&) = delete;

    bool isValid() const { return m_valid; }
    QString dbPath() const { return m_dbPath; }
    QString lastError() const { return m_lastError; }

    QList<Device> loadDevices();
    QList<DeviceTest> testsForDevice(const QString& deviceId) const;

    int deviceCount() const;
    int personCount() const;
    QString lastSync() const;
    QString sourcePath() const;

    DeviceImportResult importFromMdb(const QString& mdbPath);
    bool vacuum();

    /// Отмечает, что прибор проверен в ФГИС, но новой поверки не найдено.
    bool markFgisChecked(const QString& deviceId, const QString& checkedAt);

    /// Сохраняет отметку о найденной в ФГИС новой поверке и включает синий
    /// индикатор «Обновлено». База приборов при этом НЕ меняется: поверка
    /// остаётся только отметкой до следующего импорта из MDB.
    bool markFgisUpdate(const QString& deviceId,
                        const QString& vriId,
                        const QString& orgTitle,
                        const QString& verificationDate,
                        const QString& validDate,
                        const QString& resultDocnum,
                        const QString& checkedAt,
                        QString* error = nullptr);

private:
    bool open();
    bool ensureSchema();
    bool ensureColumn(const QString& table, const QString& column, const QString& definition);
    void recomputeActive(const QList<Device>& devices);
    void setMeta(const QString& key, const QString& value);

    QString m_dbPath;
    QString m_connectionName;
    QSqlDatabase m_db;
    bool m_valid = false;
    mutable QString m_lastError;
};
