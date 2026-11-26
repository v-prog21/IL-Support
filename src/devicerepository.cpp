#include "devicerepository.h"

#include "deviceutils.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QUuid>
#include <QVariant>

namespace {

QString makeConnectionName(const QString& prefix)
{
    return QStringLiteral("%1_%2").arg(prefix, QUuid::createUuid().toString(QUuid::WithoutBraces));
}

QString accessConnectionString(const QString& driver, const QString& path)
{
    return QStringLiteral("DRIVER={%1};DBQ=%2;ReadOnly=1;")
        .arg(driver, QDir::toNativeSeparators(path));
}

} // namespace

DeviceRepository::DeviceRepository(QString dbPath)
    : m_dbPath(std::move(dbPath))
{
    open();
}

DeviceRepository::~DeviceRepository()
{
    if (m_db.isValid()) {
        m_db.close();
        m_db = QSqlDatabase();
    }
    if (!m_connectionName.isEmpty()) {
        QSqlDatabase::removeDatabase(m_connectionName);
    }
}

bool DeviceRepository::open()
{
    if (m_dbPath.trimmed().isEmpty()) {
        m_lastError = QStringLiteral("Не задан путь к локальной базе приборов.");
        return false;
    }

    const QString dir = QFileInfo(m_dbPath).absolutePath();
    if (!QDir().mkpath(dir)) {
        m_lastError = QStringLiteral("Не удалось создать папку для базы приборов:\n%1").arg(dir);
        return false;
    }

    m_connectionName = makeConnectionName(QStringLiteral("devices"));
    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    m_db.setDatabaseName(m_dbPath);
    m_db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));

    if (!m_db.open()) {
        m_lastError = QStringLiteral("Не удалось открыть локальную базу приборов:\n%1")
                          .arg(m_db.lastError().text());
        return false;
    }

    QSqlQuery pragma(m_db);
    pragma.exec(QStringLiteral("PRAGMA busy_timeout=5000"));
    pragma.exec(QStringLiteral("PRAGMA journal_mode=DELETE"));
    pragma.exec(QStringLiteral("PRAGMA synchronous=NORMAL"));
    pragma.exec(QStringLiteral("PRAGMA foreign_keys=ON"));

    if (!ensureSchema())
        return false;

    m_valid = true;
    return true;
}

bool DeviceRepository::ensureSchema()
{
    QSqlQuery q(m_db);
    const QStringList statements = {
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS devices ("
            "  id TEXT PRIMARY KEY,"
            "  name TEXT,"
            "  reg_num TEXT,"
            "  factory_num TEXT,"
            "  inv_num TEXT DEFAULT '',"
            "  no_test INTEGER DEFAULT 0,"
            "  fac_ids TEXT,"
            "  si_err TEXT,"
            "  dop_fld3 TEXT,"
            "  active INTEGER DEFAULT 1,"
            "  data_hash TEXT,"
            "  fgis_checked_at TEXT,"
            "  fgis_update_at TEXT,"
            "  fgis_has_update INTEGER DEFAULT 0,"
            "  fgis_vri_id TEXT,"
            "  fgis_new_begin TEXT,"
            "  fgis_new_end TEXT,"
            "  fgis_new_doc TEXT,"
            "  fgis_new_org TEXT"
            ")"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS device_tests ("
            "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "  dev_id TEXT NOT NULL,"
            "  org_reg TEXT,"
            "  num_doc TEXT,"
            "  begin_date TEXT,"
            "  end_date TEXT,"
            "  vri_id TEXT,"
            "  source TEXT DEFAULT 'mdb',"
            "  FOREIGN KEY (dev_id) REFERENCES devices(id) ON DELETE CASCADE"
            ")"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_tests_dev ON device_tests(dev_id, begin_date DESC)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_tests_doc ON device_tests(num_doc)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS persons ("
            "  id_person TEXT PRIMARY KEY,"
            "  fio TEXT,"
            "  dolg TEXT"
            ")"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS meta ("
            "  key TEXT PRIMARY KEY,"
            "  value TEXT"
            ")")
    };

    for (const QString& sql : statements) {
        if (!q.exec(sql)) {
            m_lastError = QStringLiteral("Ошибка инициализации базы приборов:\n%1")
                              .arg(q.lastError().text());
            return false;
        }
    }

    // Идемпотентная миграция баз, созданных предыдущими версиями.
    struct ColumnDef { const char* name; const char* definition; };
    static const ColumnDef deviceColumns[] = {
        {"fgis_checked_at",  "TEXT"},
        {"fgis_update_at",   "TEXT"},
        {"fgis_has_update",  "INTEGER DEFAULT 0"},
        {"fgis_vri_id",      "TEXT"},
        {"fgis_new_begin",   "TEXT"},
        {"fgis_new_end",     "TEXT"},
        {"fgis_new_doc",     "TEXT"},
        {"fgis_new_org",     "TEXT"},
        {"inv_num",          "TEXT DEFAULT ''"}
    };
    for (const ColumnDef& column : deviceColumns) {
        if (!ensureColumn(QStringLiteral("devices"),
                          QLatin1String(column.name),
                          QLatin1String(column.definition))) {
            return false;
        }
    }

    static const ColumnDef testColumns[] = {
        {"vri_id", "TEXT"},
        {"source", "TEXT DEFAULT 'mdb'"}
    };
    for (const ColumnDef& column : testColumns) {
        if (!ensureColumn(QStringLiteral("device_tests"),
                          QLatin1String(column.name),
                          QLatin1String(column.definition))) {
            return false;
        }
    }

    // Индекс по vri_id создаётся после миграции колонок.
    if (!q.exec(QStringLiteral(
            "CREATE INDEX IF NOT EXISTS idx_tests_vri ON device_tests(dev_id, vri_id)"))) {
        m_lastError = QStringLiteral("Ошибка индексации базы приборов:\n%1")
                          .arg(q.lastError().text());
        return false;
    }

    // Единственный источник данных — MDB. Записи о поверках, добавленные
    // предыдущими версиями из ФГИС «Аршин», удаляются, иначе они искажают
    // дату последней поверки прибора.
    if (!q.exec(QStringLiteral(
            "DELETE FROM device_tests WHERE LOWER(COALESCE(source,'')) = 'fgis'"))) {
        m_lastError = QStringLiteral("Ошибка очистки записей ФГИС:\n%1")
                          .arg(q.lastError().text());
        return false;
    }

    return true;
}

bool DeviceRepository::ensureColumn(const QString& table, const QString& column,
                                    const QString& definition)
{
    QSqlQuery info(m_db);
    if (!info.exec(QStringLiteral("PRAGMA table_info(%1)").arg(table))) {
        m_lastError = info.lastError().text();
        return false;
    }

    while (info.next()) {
        if (info.value(1).toString().compare(column, Qt::CaseInsensitive) == 0)
            return true;
    }

    QSqlQuery alter(m_db);
    if (!alter.exec(QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 %3")
                        .arg(table, column, definition))) {
        m_lastError = QStringLiteral("Не удалось обновить схему базы приборов:\n%1")
                          .arg(alter.lastError().text());
        return false;
    }
    return true;
}

QList<Device> DeviceRepository::loadDevices()
{
    QList<Device> devices;
    if (!m_valid)
        return devices;

    QSqlQuery q(m_db);
    // Один запрос вместо трёх коррелированных подзапросов на каждую строку.
    // Последняя поверка берётся из агрегата по максимальной дате.
    const QString sql = QStringLiteral(
        "SELECT d.id, COALESCE(d.name,''), COALESCE(d.reg_num,''), COALESCE(d.factory_num,''),"
        "       COALESCE(d.no_test,0), COALESCE(d.fac_ids,''), COALESCE(d.si_err,''),"
        "       COALESCE(d.dop_fld3,''), COALESCE(d.active,1),"
        "       COALESCE(lt.begin_date,''), COALESCE(lt.end_date,''), COALESCE(tc.cnt,0),"
        "       COALESCE(d.fgis_checked_at,''), COALESCE(d.fgis_update_at,''),"
        "       COALESCE(d.fgis_has_update,0), COALESCE(d.fgis_vri_id,''),"
        "       COALESCE(d.fgis_new_begin,''), COALESCE(d.fgis_new_end,''),"
        "       COALESCE(d.fgis_new_doc,''), COALESCE(d.fgis_new_org,''),"
        "       COALESCE(d.inv_num,'')"
        "  FROM devices d"
        "  LEFT JOIN ("
        "      SELECT dev_id, MAX(begin_date) AS max_begin, COUNT(*) AS cnt"
        "        FROM device_tests GROUP BY dev_id"
        "  ) tc ON tc.dev_id = d.id"
        "  LEFT JOIN device_tests lt"
        "         ON lt.dev_id = d.id AND lt.begin_date = tc.max_begin"
        "            AND lt.id = (SELECT MAX(id) FROM device_tests t2"
        "                          WHERE t2.dev_id = d.id AND t2.begin_date = tc.max_begin)"
        " ORDER BY d.name COLLATE NOCASE");

    if (!q.exec(sql)) {
        m_lastError = q.lastError().text();
        return devices;
    }

    devices.reserve(512);
    const QDate today = QDate::currentDate();

    while (q.next()) {
        Device d;
        d.id          = q.value(0).toString();
        d.name        = q.value(1).toString();
        d.regNum      = q.value(2).toString();
        d.factoryNum  = q.value(3).toString();
        d.noTest      = q.value(4).toInt();
        d.facIds      = q.value(5).toString();
        d.siErr       = q.value(6).toString();
        d.dopFld3     = q.value(7).toString();
        d.active      = q.value(8).toInt() != 0;
        d.latestBegin = DeviceUtils::normalizeDate(q.value(9));
        d.latestEnd   = DeviceUtils::normalizeDate(q.value(10));
        d.testCount   = q.value(11).toInt();
        d.fgisCheckedAt = q.value(12).toString();
        d.fgisUpdateAt  = q.value(13).toString();
        d.fgisHasUpdate = q.value(14).toInt() != 0;
        d.fgisVriId     = q.value(15).toString();
        d.fgisNewBegin  = DeviceUtils::normalizeDate(q.value(16));
        d.fgisNewEnd    = DeviceUtils::normalizeDate(q.value(17));
        d.fgisNewDoc    = q.value(18).toString();
        d.fgisNewOrg    = q.value(19).toString();
        d.inventoryNum  = q.value(20).toString().trimmed();

        // Пересчитываем активность в памяти, чтобы UI сразу видел актуальный
        // статус без лишних записей в базу при каждом открытии вкладки.
        const QDate end = DeviceUtils::parseDate(d.latestEnd);
        if (end.isValid())
            d.active = (end >= today);
        devices << d;
    }

    return devices;
}

void DeviceRepository::recomputeActive(const QList<Device>& devices)
{
    if (devices.isEmpty())
        return;

    QSqlQuery update(m_db);
    update.prepare(QStringLiteral("UPDATE devices SET active = ? WHERE id = ? AND active <> ?"));

    const QDate today = QDate::currentDate();
    bool inTransaction = m_db.transaction();

    for (const Device& d : devices) {
        const QDate end = DeviceUtils::parseDate(d.latestEnd);
        const bool active = !(end.isValid() && end < today);
        if (active == d.active)
            continue;

        update.bindValue(0, active ? 1 : 0);
        update.bindValue(1, d.id);
        update.bindValue(2, d.active ? 1 : 0);
        update.exec();
    }

    if (inTransaction)
        m_db.commit();
}

QList<DeviceTest> DeviceRepository::testsForDevice(const QString& deviceId) const
{
    QList<DeviceTest> tests;
    if (!m_valid || deviceId.isEmpty())
        return tests;

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "SELECT COALESCE(org_reg,''), COALESCE(num_doc,''),"
        "       COALESCE(begin_date,''), COALESCE(end_date,''),"
        "       COALESCE(vri_id,''), COALESCE(source,'mdb')"
        "  FROM device_tests WHERE dev_id = ?"
        " ORDER BY begin_date DESC, id DESC"));
    q.addBindValue(deviceId);
    if (!q.exec()) {
        m_lastError = q.lastError().text();
        return tests;
    }

    while (q.next()) {
        DeviceTest t;
        t.orgReg    = q.value(0).toString();
        t.numDoc    = q.value(1).toString();
        t.beginDate = DeviceUtils::normalizeDate(q.value(2));
        t.endDate   = DeviceUtils::normalizeDate(q.value(3));
        t.vriId     = q.value(4).toString();
        t.source    = q.value(5).toString();
        tests << t;
    }
    return tests;
}

int DeviceRepository::deviceCount() const
{
    if (!m_valid)
        return 0;
    QSqlQuery q(m_db);
    if (q.exec(QStringLiteral("SELECT COUNT(*) FROM devices")) && q.next())
        return q.value(0).toInt();
    return 0;
}

int DeviceRepository::personCount() const
{
    if (!m_valid)
        return 0;
    QSqlQuery q(m_db);
    if (q.exec(QStringLiteral("SELECT COUNT(*) FROM persons")) && q.next())
        return q.value(0).toInt();
    return 0;
}

QString DeviceRepository::lastSync() const
{
    if (!m_valid)
        return {};
    QSqlQuery q(m_db);
    if (q.exec(QStringLiteral("SELECT value FROM meta WHERE key = 'last_sync'")) && q.next())
        return q.value(0).toString();
    return {};
}

QString DeviceRepository::sourcePath() const
{
    if (!m_valid)
        return {};
    QSqlQuery q(m_db);
    if (q.exec(QStringLiteral("SELECT value FROM meta WHERE key = 'source_path'")) && q.next())
        return q.value(0).toString();
    return {};
}

void DeviceRepository::setMeta(const QString& key, const QString& value)
{
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO meta(key, value) VALUES (?, ?)"));
    q.addBindValue(key);
    q.addBindValue(value);
    q.exec();
}

DeviceImportResult DeviceRepository::importFromMdb(const QString& mdbPath)
{
    DeviceImportResult result;

    if (!m_valid) {
        result.error = m_lastError.isEmpty()
                           ? QStringLiteral("Локальная база приборов недоступна.")
                           : m_lastError;
        return result;
    }

    const QFileInfo fileInfo(mdbPath);
    if (!fileInfo.exists() || !fileInfo.isFile()) {
        result.error = QStringLiteral("Файл MDB не найден:\n%1").arg(mdbPath);
        return result;
    }

    QList<Device> devices;
    QHash<QString, QList<DeviceTest>> testsByDevice;
    QHash<QString, QString> latestEndByDevice;

    struct PersonRow { QString id; QString fio; QString dolg; };
    QList<PersonRow> persons;

    const QString mdbConnectionName = makeConnectionName(QStringLiteral("mdb_import"));
    QString accessError;

    {
        QSqlDatabase mdb = QSqlDatabase::addDatabase(QStringLiteral("QODBC"), mdbConnectionName);
        mdb.setDatabaseName(accessConnectionString(
            QStringLiteral("Microsoft Access Driver (*.mdb, *.accdb)"), fileInfo.absoluteFilePath()));

        if (!mdb.open()) {
            accessError = mdb.lastError().text();
            mdb.setDatabaseName(accessConnectionString(
                QStringLiteral("Microsoft Access Driver (*.mdb)"), fileInfo.absoluteFilePath()));
            if (!mdb.open()) {
                accessError += QStringLiteral("\n") + mdb.lastError().text();
            }
        }

        if (!mdb.isOpen()) {
            result.error = QStringLiteral(
                "Не удалось подключиться к базе MDB.\n%1\n\n"
                "Проверьте, что установлен драйвер Microsoft Access Database Engine "
                "той же разрядности, что и приложение.")
                .arg(accessError.trimmed());
            mdb = QSqlDatabase();
            QSqlDatabase::removeDatabase(mdbConnectionName);
            return result;
        }

        // --- Приборы -----------------------------------------------------
        {
            QSqlQuery q(mdb);
            q.setForwardOnly(true);
            if (!q.exec(QStringLiteral(
                    "SELECT id, name, reg_num, factory_num, no_test, fac_ids, si_err, dop_fld3"
                    " FROM ATT_DEVICE"))) {
                result.error = QStringLiteral("Не удалось прочитать таблицу ATT_DEVICE:\n%1")
                                   .arg(q.lastError().text());
                mdb.close();
                mdb = QSqlDatabase();
                QSqlDatabase::removeDatabase(mdbConnectionName);
                return result;
            }

            devices.reserve(512);
            while (q.next()) {
                Device d;
                d.id         = q.value(0).toString().trimmed();
                if (d.id.isEmpty())
                    continue;
                d.name       = q.value(1).toString().trimmed();
                d.regNum     = q.value(2).toString().trimmed();
                d.factoryNum = q.value(3).toString().trimmed();
                d.noTest     = q.value(4).toInt();
                d.facIds     = q.value(5).toString().trimmed();
                d.siErr      = q.value(6).toString().trimmed();
                d.dopFld3    = q.value(7).toString().trimmed();
                devices << d;
            }
        }

        // --- Поверки -----------------------------------------------------
        {
            QSqlQuery q(mdb);
            q.setForwardOnly(true);
            if (!q.exec(QStringLiteral(
                    "SELECT dev_id, org_reg, num_doc, begin_date, end_date"
                    " FROM ATT_DEVICE_TEST ORDER BY begin_date"))) {
                result.error = QStringLiteral("Не удалось прочитать таблицу ATT_DEVICE_TEST:\n%1")
                                   .arg(q.lastError().text());
                mdb.close();
                mdb = QSqlDatabase();
                QSqlDatabase::removeDatabase(mdbConnectionName);
                return result;
            }

            while (q.next()) {
                const QString devId = q.value(0).toString().trimmed();
                if (devId.isEmpty())
                    continue;

                DeviceTest t;
                t.orgReg    = q.value(1).toString().trimmed();
                t.numDoc    = q.value(2).toString().trimmed();
                t.beginDate = DeviceUtils::normalizeDate(q.value(3));
                t.endDate   = DeviceUtils::normalizeDate(q.value(4));
                testsByDevice[devId] << t;

                const QDate end = DeviceUtils::parseDate(t.endDate);
                const QString current = latestEndByDevice.value(devId);
                const QDate currentDate = DeviceUtils::parseDate(current);
                if (end.isValid() && (!currentDate.isValid() || end > currentDate))
                    latestEndByDevice[devId] = end.toString(Qt::ISODate);
            }
        }

        // --- Персонал ----------------------------------------------------
        {
            QSqlQuery q(mdb);
            q.setForwardOnly(true);
            if (q.exec(QStringLiteral("SELECT id, fio, dolg FROM ATT_PERSON"))) {
                while (q.next()) {
                    PersonRow p;
                    p.id   = q.value(0).toString().trimmed();
                    p.fio  = q.value(1).toString().trimmed();
                    p.dolg = q.value(2).toString().trimmed();
                    if (!p.id.isEmpty())
                        persons << p;
                }
            }
            // Отсутствие таблицы персонала не считается критичной ошибкой.
        }

        // --- Инвентарные номера (ATT_DOP_INFO.info3) --------------------
        {
            QHash<QString, QString> invByDevId;
            QString table = QStringLiteral("ATT_DOP_INFO");
            {
                const QStringList tables = mdb.tables(QSql::Tables);
                for (const QString& t : tables) {
                    if (t.compare(QStringLiteral("ATT_DOP_INFO"), Qt::CaseInsensitive) == 0) {
                        table = t;
                        break;
                    }
                }
            }

            QString devIdCol;
            QString info3Col;
            QSqlRecord rec = mdb.record(table);
            if (rec.isEmpty()) {
                QSqlQuery probe(mdb);
                probe.setForwardOnly(true);
                if (probe.exec(QStringLiteral("SELECT TOP 1 * FROM [%1]").arg(table)))
                    rec = probe.record();
            }
            for (int i = 0; i < rec.count(); ++i) {
                const QString field = rec.fieldName(i).trimmed();
                const QString lower = field.toLower();
                if (devIdCol.isEmpty()
                    && (lower == QLatin1String("dev_id") || lower == QLatin1String("dev_num")
                        || lower == QLatin1String("device_id") || lower == QLatin1String("id_dev"))) {
                    devIdCol = field;
                }
                if (info3Col.isEmpty()
                    && (lower == QLatin1String("info3") || lower == QLatin1String("inv_num")
                        || lower == QLatin1String("inventory_num") || lower == QLatin1String("inventory"))) {
                    info3Col = field;
                }
            }

            bool ok = false;
            if (!devIdCol.isEmpty() && !info3Col.isEmpty()) {
                QSqlQuery q(mdb);
                q.setForwardOnly(true);
                ok = q.exec(QStringLiteral("SELECT [%1], [%2] FROM [%3]")
                                .arg(devIdCol, info3Col, table));
                if (ok) {
                    while (q.next()) {
                        const QString devId = q.value(0).toString().trimmed();
                        const QString inv = q.value(1).toString().trimmed();
                        if (!devId.isEmpty() && !inv.isEmpty())
                            invByDevId.insert(devId, inv);
                    }
                } else {
                    qWarning() << "ATT_DOP_INFO read failed:" << q.lastError().text();
                }
            } else {
                QSqlQuery q(mdb);
                q.setForwardOnly(true);
                ok = q.exec(QStringLiteral("SELECT [dev_id], [info3] FROM [ATT_DOP_INFO]"));
                if (!ok) {
                    q = QSqlQuery(mdb);
                    q.setForwardOnly(true);
                    ok = q.exec(QStringLiteral("SELECT dev_id, info3 FROM ATT_DOP_INFO"));
                }
                if (ok) {
                    while (q.next()) {
                        const QString devId = q.value(0).toString().trimmed();
                        const QString inv = q.value(1).toString().trimmed();
                        if (!devId.isEmpty() && !inv.isEmpty())
                            invByDevId.insert(devId, inv);
                    }
                } else {
                    QStringList cols;
                    for (int i = 0; i < rec.count(); ++i)
                        cols << rec.fieldName(i);
                    qWarning() << "ATT_DOP_INFO inventory read failed:"
                               << q.lastError().text()
                               << "columns:" << cols;
                }
            }

            if (!invByDevId.isEmpty()) {
                for (Device& d : devices)
                    d.inventoryNum = invByDevId.value(d.id);
                qInfo() << "Loaded inventory numbers from ATT_DOP_INFO:" << invByDevId.size();
            } else {
                QStringList cols;
                for (int i = 0; i < rec.count(); ++i)
                    cols << rec.fieldName(i);
                qWarning() << "Inventory numbers not loaded from ATT_DOP_INFO;"
                           << "devIdCol=" << devIdCol << "info3Col=" << info3Col
                           << "columns=" << cols;
            }
        }

        mdb.close();
    }
    QSqlDatabase::removeDatabase(mdbConnectionName);

    // --- Сохранение в локальную SQLite ----------------------------------
    // Импорт из MDB полностью заменяет кэш приборов, включая отметки ФГИС:
    // синие индикаторы «Обновлено» сбрасываются, пока MDB не обновят.
    if (!m_db.transaction()) {
        result.error = QStringLiteral("Не удалось начать транзакцию:\n%1")
                           .arg(m_db.lastError().text());
        return result;
    }

    auto rollback = [this](const QString& message) {
        m_db.rollback();
        DeviceImportResult r;
        r.error = message;
        return r;
    };

    QSqlQuery q(m_db);
    for (const QString& sql : {
             QStringLiteral("DELETE FROM device_tests"),
             QStringLiteral("DELETE FROM devices"),
             QStringLiteral("DELETE FROM persons")}) {
        if (!q.exec(sql))
            return rollback(QStringLiteral("Ошибка очистки локальной базы:\n%1")
                                .arg(q.lastError().text()));
    }

    QSqlQuery insDevice(m_db);
    insDevice.prepare(QStringLiteral(
        "INSERT INTO devices"
        " (id, name, reg_num, factory_num, inv_num, no_test, fac_ids, si_err, dop_fld3, active, data_hash)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));

    QSqlQuery insTest(m_db);
    insTest.prepare(QStringLiteral(
        "INSERT INTO device_tests (dev_id, org_reg, num_doc, begin_date, end_date, vri_id, source)"
        " VALUES (?, ?, ?, ?, ?, ?, ?)"));

    const QDate today = QDate::currentDate();

    for (const Device& d : devices) {
        const QString endRaw = latestEndByDevice.value(d.id);
        const QDate end = DeviceUtils::parseDate(endRaw);
        const bool active = !(end.isValid() && end < today);

        const QByteArray hashInput = (d.id + d.name + d.factoryNum + d.facIds + d.siErr).toUtf8();
        const QString hash = QString::fromLatin1(
            QCryptographicHash::hash(hashInput, QCryptographicHash::Md5).toHex());

        insDevice.bindValue(0, d.id);
        insDevice.bindValue(1, d.name);
        insDevice.bindValue(2, d.regNum);
        insDevice.bindValue(3, d.factoryNum);
        insDevice.bindValue(4, d.inventoryNum);
        insDevice.bindValue(5, d.noTest);
        insDevice.bindValue(6, d.facIds);
        insDevice.bindValue(7, d.siErr);
        insDevice.bindValue(8, d.dopFld3);
        insDevice.bindValue(9, active ? 1 : 0);
        insDevice.bindValue(10, hash);
        if (!insDevice.exec())
            return rollback(QStringLiteral("Ошибка записи прибора «%1»:\n%2")
                                .arg(d.name, insDevice.lastError().text()));

        for (const DeviceTest& t : testsByDevice.value(d.id)) {
            insTest.bindValue(0, d.id);
            insTest.bindValue(1, t.orgReg);
            insTest.bindValue(2, t.numDoc);
            insTest.bindValue(3, t.beginDate);
            insTest.bindValue(4, t.endDate);
            insTest.bindValue(5, t.vriId);
            insTest.bindValue(6, QStringLiteral("mdb"));
            if (!insTest.exec())
                return rollback(QStringLiteral("Ошибка записи поверки:\n%1")
                                    .arg(insTest.lastError().text()));
        }
    }

    // --- Отметки ФГИС не восстанавливаются ------------------------------
    // Данные базы полностью берутся из MDB, поэтому после переимпорта
    // синие индикаторы «Обновлено» сбрасываются.

    QSqlQuery insPerson(m_db);
    insPerson.prepare(QStringLiteral(
        "INSERT OR REPLACE INTO persons (id_person, fio, dolg) VALUES (?, ?, ?)"));
    for (const PersonRow& p : persons) {
        insPerson.bindValue(0, p.id);
        insPerson.bindValue(1, p.fio);
        insPerson.bindValue(2, p.dolg);
        if (!insPerson.exec())
            return rollback(QStringLiteral("Ошибка записи персонала:\n%1")
                                .arg(insPerson.lastError().text()));
    }

    setMeta(QStringLiteral("last_sync"),
            QDateTime::currentDateTime().toString(QStringLiteral("dd.MM.yyyy HH:mm")));
    setMeta(QStringLiteral("source_path"), fileInfo.absoluteFilePath());
    setMeta(QStringLiteral("source_mtime"),
            QString::number(fileInfo.lastModified().toSecsSinceEpoch()));
    setMeta(QStringLiteral("device_count"), QString::number(devices.size()));
    setMeta(QStringLiteral("person_count"), QString::number(persons.size()));

    if (!m_db.commit())
        return rollback(QStringLiteral("Не удалось сохранить данные:\n%1")
                            .arg(m_db.lastError().text()));

    m_lastError.clear();
    result.ok = true;
    result.devices = devices.size();
    result.persons = persons.size();
    return result;
}

bool DeviceRepository::markFgisChecked(const QString& deviceId, const QString& checkedAt)
{
    if (!m_valid || deviceId.isEmpty())
        return false;

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("UPDATE devices SET fgis_checked_at = ? WHERE id = ?"));
    q.addBindValue(checkedAt);
    q.addBindValue(deviceId);
    if (!q.exec()) {
        m_lastError = q.lastError().text();
        return false;
    }
    return true;
}

bool DeviceRepository::markFgisUpdate(const QString& deviceId,
                                      const QString& vriId,
                                      const QString& orgTitle,
                                      const QString& verificationDate,
                                      const QString& validDate,
                                      const QString& resultDocnum,
                                      const QString& checkedAt,
                                      QString* error)
{
    auto fail = [this, error](const QString& message) {
        if (error)
            *error = message;
        m_lastError = message;
        return false;
    };

    if (!m_valid || deviceId.isEmpty())
        return fail(QStringLiteral("Локальная база приборов недоступна."));

    // Меняется только отметка о результате проверки. История поверок и дата
    // последней поверки остаются такими, какие пришли из MDB.
    QSqlQuery update(m_db);
    update.prepare(QStringLiteral(
        "UPDATE devices SET fgis_checked_at = ?, fgis_update_at = ?, fgis_has_update = 1,"
        "       fgis_vri_id = ?, fgis_new_begin = ?, fgis_new_end = ?,"
        "       fgis_new_doc = ?, fgis_new_org = ?"
        " WHERE id = ?"));
    update.addBindValue(checkedAt);
    update.addBindValue(checkedAt);
    update.addBindValue(vriId.trimmed());
    update.addBindValue(DeviceUtils::normalizeDate(verificationDate));
    update.addBindValue(DeviceUtils::normalizeDate(validDate));
    update.addBindValue(resultDocnum.trimmed());
    update.addBindValue(orgTitle);
    update.addBindValue(deviceId);
    if (!update.exec()) {
        return fail(QStringLiteral("Ошибка сохранения отметки ФГИС:\n%1")
                        .arg(update.lastError().text()));
    }
    if (update.numRowsAffected() <= 0) {
        return fail(QStringLiteral("Прибор «%1» не найден в базе.").arg(deviceId));
    }

    if (error)
        error->clear();
    return true;
}

bool DeviceRepository::vacuum()
{
    if (!m_valid)
        return false;
    QSqlQuery q(m_db);
    if (!q.exec(QStringLiteral("VACUUM"))) {
        m_lastError = q.lastError().text();
        return false;
    }
    q.exec(QStringLiteral("ANALYZE"));
    return true;
}
