#include <QCoreApplication>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QUrl>
#include <QUrlQuery>

#include <cstdio>

#include "deviceutils.h"
#include "devicerepository.h"
#include "fgisclient.h"

namespace {

int g_failures = 0;

void check(bool ok, const QString& what)
{
    if (ok) {
        std::printf("  ok   %s\n", qPrintable(what));
    } else {
        std::printf("  FAIL %s\n", qPrintable(what));
        ++g_failures;
    }
}

QString tempRoot(const QString& name)
{
    const QString path = QDir::tempPath() + QStringLiteral("/supportil_selftest_")
                         + name + QStringLiteral("_")
                         + QString::number(QCoreApplication::applicationPid());
    QDir(path).removeRecursively();
    QDir().mkpath(path);
    return path;
}

// ---------------------------------------------------------------------
//  Приборы и ФГИС: лаборатория, даты, миграция схемы, новая поверка.
// ---------------------------------------------------------------------
void testDevicesFgis()
{
    std::printf("\n[devices/fgis]\n");

    check(DeviceUtils::isOurLab(QStringLiteral("ООО «Территория БЕЗОПАСНОСТЬ»")),
          QStringLiteral("лаборатория распознаётся в любом регистре"));
    check(DeviceUtils::isOurLab(QStringLiteral("Территория чего-то, безопасность и ещё слова")),
          QStringLiteral("лаборатория распознаётся с лишними словами"));
    check(DeviceUtils::isOurLab(QStringLiteral("безопасность — территория")),
          QStringLiteral("порядок слов не важен"));
    check(!DeviceUtils::isOurLab(QStringLiteral("Территория без опасности")),
          QStringLiteral("нужны оба слова"));
    check(!DeviceUtils::isOurLab(QStringLiteral("ООО Ромашка")),
          QStringLiteral("чужая лаборатория не принимается"));

    check(DeviceUtils::sameOrganization(QStringLiteral("АО \"ГосНИИхиманалит\""),
                                        QStringLiteral("АО «ГосНИИхиманалит»")),
          QStringLiteral("кавычки в названии организации не важны"));
    check(!DeviceUtils::sameOrganization(QStringLiteral("ФБУ «Иркутский ЦСМ»"),
                                         QStringLiteral("ФБУ «Тюменский ЦСМ»")),
          QStringLiteral("разные организации не совпадают"));

    // URL запроса к API: тот же набор параметров, что проверен вручную.
    {
        FgisSearchParams params;
        params.miNumber = QStringLiteral("3648");
        params.mitNumber = QStringLiteral("39982-14");
        params.verificationDateStart = QStringLiteral("2025-10-16");
        params.rows = 100;
        params.sortByVerificationDateDesc = true;

        const QUrl url = FgisClient::buildSearchUrl(params);
        const QUrlQuery query(url);
        check(url.path().endsWith(QStringLiteral("/eapi/vri")),
              QStringLiteral("адрес API — eapi/vri"));
        check(query.queryItemValue(QStringLiteral("mi_number")) == QLatin1String("3648"),
              QStringLiteral("заводской номер попадает в mi_number"));
        check(query.queryItemValue(QStringLiteral("mit_number")) == QLatin1String("39982-14"),
              QStringLiteral("рег. номер попадает в mit_number"));
        check(query.queryItemValue(QStringLiteral("verification_date_start"))
                  == QLatin1String("2025-10-16"),
              QStringLiteral("начало диапазона дат передаётся"));
        check(query.queryItemValue(QStringLiteral("sort"))
                  == QLatin1String("verification_date desc"),
              QStringLiteral("сортировка по дате передаётся"));
        check(query.queryItemValue(QStringLiteral("rows")) == QLatin1String("100"),
              QStringLiteral("количество строк передаётся"));
        check(!query.hasQueryItem(QStringLiteral("year")),
              QStringLiteral("год не ограничивает атрибутивный поиск"));
    }

    // Выбор подходящей записи среди нескольких результатов ФГИС.
    auto makeResult = [](const char* vriId, const char* date, const QString& org,
                         bool applicable = true, const QString& miOwner = QString()) {
        FgisVriResult result;
        result.vriId = QString::fromLatin1(vriId);
        result.verificationDate = QString::fromLatin1(date);
        result.orgTitle = org;
        result.miOwner = miOwner;
        result.applicability = applicable;
        return result;
    };

    const QString storedDate = QStringLiteral("2025-10-16");
    {
        QList<FgisVriResult> results;
        results << makeResult("new", "2026-09-18", QStringLiteral("АО «ГосНИИхиманалит»"))
                << makeResult("old", "2025-10-16", QStringLiteral("АО \"ГосНИИхиманалит\""));
        const FgisVriResult chosen = chooseLatestVerification(
            results, storedDate, QStringLiteral("АО \"ГосНИИхиманалит\""));
        check(chosen.vriId == QLatin1String("new"),
              QStringLiteral("выбрана свежая поверка той же организации"));
    }
    {
        QList<FgisVriResult> results;
        results << makeResult("lab-old", "2024-01-01",
                              QStringLiteral("ФБУ «Иркутский ЦСМ»"), true,
                              QStringLiteral("ООО «Территория безопасности»"))
                << makeResult("lab-new", "2025-12-01",
                              QStringLiteral("ФБУ «Тюменский ЦСМ»"), true,
                              QStringLiteral("ООО «Территория безопасности плюс»"))
                << makeResult("other", "2026-01-01", QStringLiteral("ФБУ «Иркутский ЦСМ»"));
        const FgisVriResult chosen =
            chooseLatestVerification(results, storedDate, QString());
        check(chosen.vriId == QLatin1String("lab-new"),
              QStringLiteral("предпочтение отдано владельцу СИ «Территория безопасности»"));
    }
    {
        QList<FgisVriResult> results;
        results << makeResult("org-only", "2026-06-01",
                              QStringLiteral("ООО «Территория безопасности»"), true,
                              QStringLiteral("Другая организация"))
                << makeResult("newer", "2026-07-01",
                              QStringLiteral("ФБУ «Тюменский ЦСМ»"), true,
                              QStringLiteral("Третья организация"));
        const FgisVriResult chosen =
            chooseLatestVerification(results, storedDate, QString());
        check(chosen.vriId == QLatin1String("newer"),
              QStringLiteral("орган поверитель «Территория безопасности» без владельца СИ не приоритетен"));
    }
    {
        QList<FgisVriResult> results;
        results << makeResult("older", "2025-11-01", QStringLiteral("ФБУ «Иркутский ЦСМ»"))
                << makeResult("newer", "2026-02-01", QStringLiteral("ФБУ «Тюменский ЦСМ»"));
        const FgisVriResult chosen =
            chooseLatestVerification(results, storedDate, QString());
        check(chosen.vriId == QLatin1String("newer"),
              QStringLiteral("без совпадений берётся самая свежая запись"));
    }
    {
        QList<FgisVriResult> results;
        results << makeResult("dead", "2027-01-01", QStringLiteral("ФБУ «Иркутский ЦСМ»"), false)
                << makeResult("live", "2026-03-01", QStringLiteral("ФБУ «Тюменский ЦСМ»"));
        const FgisVriResult chosen =
            chooseLatestVerification(results, storedDate, QString());
        check(chosen.vriId == QLatin1String("live"),
              QStringLiteral("аннулированная запись игнорируется"));
    }
    check(chooseLatestVerification({}, storedDate, QString()).vriId.isEmpty(),
          QStringLiteral("пустой ответ ФГИС не даёт новой поверки"));

    check(DeviceUtils::compareVerificationDates(QStringLiteral("2026-05-01"),
                                                QStringLiteral("2025-05-01")) > 0,
          QStringLiteral("более новая дата определяется"));
    check(DeviceUtils::compareVerificationDates(QStringLiteral("2025-05-01"),
                                                QStringLiteral("2025-05-01")) == 0,
          QStringLiteral("равные даты распознаются"));
    check(DeviceUtils::compareVerificationDates(QStringLiteral("2024-05-01"),
                                                QStringLiteral("2025-05-01")) < 0,
          QStringLiteral("старая дата не считается новой"));

    // ФГИС «Аршин» возвращает даты в формате ДД.ММ.ГГГГ.
    check(DeviceUtils::parseDate(QStringLiteral("01.07.2026")).isValid(),
          QStringLiteral("дата ФГИС ДД.ММ.ГГГГ распознаётся"));
    check(DeviceUtils::compareVerificationDates(QStringLiteral("01.07.2026"),
                                                QStringLiteral("2026-07-01")) == 0,
          QStringLiteral("дата ФГИС сравнивается с датой базы"));

    const QString today = QDate::currentDate().toString(Qt::ISODate);
    const QString inThree = QDate::currentDate().addDays(3).toString(Qt::ISODate);
    const QString inTwenty = QDate::currentDate().addDays(20).toString(Qt::ISODate);
    check(DeviceUtils::expiresSoon(inThree), QStringLiteral("истекает через 3 дня — в списке ФГИС"));
    check(DeviceUtils::expiresSoon(QStringLiteral("2000-01-01")),
          QStringLiteral("просроченная поверка — в списке ФГИС"));
    check(!DeviceUtils::expiresSoon(inTwenty), QStringLiteral("20 дней — ещё не в списке"));
    check(!DeviceUtils::expiresSoon(QString()), QStringLiteral("без даты — не в списке"));
    Q_UNUSED(today)

    const QString root = tempRoot(QStringLiteral("devices"));
    const QString dbPath = root + QStringLiteral("/devices.db");

    // Готовим базу со старой схемой — проверяем идемпотентную миграцию.
    {
        const QString connection = QStringLiteral("legacy_devices");
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(dbPath);
            check(db.open(), QStringLiteral("создана старая база приборов"));
            QSqlQuery q(db);
            check(q.exec(QStringLiteral(
                      "CREATE TABLE devices ("
                      " id TEXT PRIMARY KEY, name TEXT, reg_num TEXT, factory_num TEXT,"
                      " no_test INTEGER DEFAULT 0, fac_ids TEXT, si_err TEXT, dop_fld3 TEXT,"
                      " active INTEGER DEFAULT 1, data_hash TEXT)")),
                  QStringLiteral("старая таблица devices создана"));
            check(q.exec(QStringLiteral(
                      "CREATE TABLE device_tests ("
                      " id INTEGER PRIMARY KEY AUTOINCREMENT, dev_id TEXT NOT NULL,"
                      " org_reg TEXT, num_doc TEXT, begin_date TEXT, end_date TEXT)")),
                  QStringLiteral("старая таблица device_tests создана"));
            check(q.exec(QStringLiteral(
                      "INSERT INTO devices (id, name, reg_num, factory_num)"
                      " VALUES ('1', 'Тестовый прибор', '12345-10', 'ABC-001')")),
                  QStringLiteral("тестовый прибор добавлен"));
            check(q.exec(QStringLiteral(
                      "INSERT INTO device_tests (dev_id, org_reg, num_doc, begin_date, end_date)"
                      " VALUES ('1', 'Лаборатория', 'СВ-1', '2020-01-01', '2021-01-01')")),
                  QStringLiteral("старая поверка добавлена"));
            db.close();
        }
        QSqlDatabase::removeDatabase(connection);
    }

    {
        DeviceRepository repo(dbPath);
        check(repo.isValid(), QStringLiteral("репозиторий открыл старую базу"));

        QList<Device> devices = repo.loadDevices();
        check(devices.size() == 1, QStringLiteral("прибор загружен"));
        if (!devices.isEmpty()) {
            check(!devices.first().fgisHasUpdate,
                  QStringLiteral("у прибора ещё нет новой поверки"));
            check(devices.first().latestBegin == QLatin1String("2020-01-01"),
                  QStringLiteral("дата старой поверки прочитана"));
        }

        check(repo.markFgisChecked(QStringLiteral("1"),
                                   QStringLiteral("17.11.2026 12:00")),
              QStringLiteral("отметка проверки ФГИС сохранена"));

        QString error;
        check(repo.markFgisUpdate(
                  QStringLiteral("1"), QStringLiteral("2-123456"),
                  QStringLiteral("ООО «Территория безопасности»"),
                  QStringLiteral("2026-05-01"), QStringLiteral("2027-05-01"),
                  QStringLiteral("СВ-2"), QStringLiteral("17.11.2026 12:05"), &error),
              QStringLiteral("отметка о новой поверке сохранена: %1").arg(error));

        devices = repo.loadDevices();
        check(devices.size() == 1, QStringLiteral("прибор перечитан"));
        if (!devices.isEmpty()) {
            const Device& device = devices.first();
            check(device.fgisHasUpdate, QStringLiteral("включён синий индикатор «Обновлено»"));
            check(device.fgisVriId == QLatin1String("2-123456"),
                  QStringLiteral("vri_id новой поверки сохранён"));
            check(device.fgisNewBegin == QLatin1String("2026-05-01"),
                  QStringLiteral("дата новой поверки сохранена в отметке ФГИС"));
            check(device.latestBegin == QLatin1String("2020-01-01")
                      && device.latestEnd == QLatin1String("2021-01-01"),
                  QStringLiteral("даты последней поверки остались из MDB"));
            check(device.testCount == 1, QStringLiteral("история поверок не изменилась"));
        }

        const QList<DeviceTest> tests = repo.testsForDevice(QStringLiteral("1"));
        check(tests.size() == 1 && tests.first().source != QLatin1String("fgis"),
              QStringLiteral("в историю не добавлены записи ФГИС"));

        check(repo.vacuum(), QStringLiteral("оптимизация базы приборов работает"));
    }

    // Записи ФГИС, оставшиеся от предыдущих версий, удаляются при открытии:
    // единственный источник данных — MDB.
    {
        const QString connection = QStringLiteral("legacy_fgis_insert");
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(dbPath);
            if (db.open()) {
                QSqlQuery q(db);
                q.exec(QStringLiteral(
                    "INSERT INTO device_tests"
                    " (dev_id, org_reg, num_doc, begin_date, end_date, vri_id, source)"
                    " VALUES ('1', 'ФГИС', 'СВ-9', '2026-06-01', '2027-06-01', '9-999', 'fgis')"));
                db.close();
            }
        }
        QSqlDatabase::removeDatabase(connection);
    }
    {
        DeviceRepository repo(dbPath);
        const QList<DeviceTest> tests = repo.testsForDevice(QStringLiteral("1"));
        check(tests.size() == 1, QStringLiteral("устаревшая запись ФГИС удалена при открытии"));
        const QList<Device> devices = repo.loadDevices();
        check(!devices.isEmpty() && devices.first().latestBegin == QLatin1String("2020-01-01"),
              QStringLiteral("дата поверки снова берётся из MDB"));
    }

    QDir(root).removeRecursively();
}

} // namespace

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("SupportILSelfTest"));

    std::printf("Support IL self-test\n");
    testDevicesFgis();

    if (g_failures == 0) {
        std::printf("\nALL TESTS PASSED\n");
        return 0;
    }

    std::printf("\n%d TEST(S) FAILED\n", g_failures);
    return 1;
}
