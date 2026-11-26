#pragma once

#include <QList>
#include <QObject>
#include <QString>

class QJsonObject;
class QJsonValue;
class QNetworkAccessManager;
class QUrl;

struct FgisVriResult {
    QString vriId;
    QString miNumber;
    QString mitNumber;
    QString mitTitle;
    QString mitNotation;
    QString miModification;
    QString resultDocnum;
    QString verificationDate;
    QString validDate;
    QString orgTitle;
    QString miOwner; // владелец СИ (из vri/miInfo)
    bool applicability = true;
};

/// Параметры атрибутивного поиска ФГИС «Аршин» (eapi/vri).
struct FgisSearchParams {
    QString searchText;
    QString miNumber;
    QString mitNumber;
    QString resultDocnum;
    QString verificationDateStart;
    QString verificationDateEnd;
    int year = 0;
    int rows = 50;
    int start = 0;
    bool sortByVerificationDateDesc = true;

    bool isEmpty() const
    {
        return searchText.trimmed().isEmpty()
            && miNumber.trimmed().isEmpty()
            && mitNumber.trimmed().isEmpty()
            && resultDocnum.trimmed().isEmpty()
            && verificationDateStart.trimmed().isEmpty()
            && verificationDateEnd.trimmed().isEmpty()
            && year <= 0;
    }
};

/// Выбирает наиболее подходящую запись о поверке среди полученных из ФГИС.
/// Аннулированные записи игнорируются. Если записей несколько, предпочтение
/// отдаётся записям, где владелец СИ — «Территория безопасности», затем —
/// организации, выполнявшей последнюю поверку по базе, иначе — самой свежей.
/// `storedDate` — дата последней поверки в локальной базе.
FgisVriResult chooseLatestVerification(const QList<FgisVriResult>& candidates,
                                       const QString& storedDate,
                                       const QString& storedOrg = QString());

/// Клиент публичного интерфейса ФГИС «Аршин» (eapi/vri).
/// Поддерживает атрибутивный поиск и открытие прямой карточки по vri_id.
class FgisClient : public QObject {
    Q_OBJECT
public:
    explicit FgisClient(QObject* parent = nullptr);

    /// Атрибутивный поиск. Результат приходит сигналом searchFinished.
    void searchAttributes(const FgisSearchParams& params, int requestId = 0);

    /// Поиск последней поверки конкретного прибора.
    void fetchLatest(const QString& miNumber, const QString& mitNumber,
                     const QString& verificationDateStart, int requestId = 0);

    /// Открывает карточку поверки. Если известен vri_id — сразу по прямой
    /// ссылке; иначе карточка находится через API по номеру документа.
    /// Поиск в адресной строке браузера не используется.
    void openVerification(const QString& vriId, const QString& numDoc = QString());

    static QString directCardUrl(const QString& vriId);

    /// Собирает URL запроса к eapi/vri (используется и в автотестах).
    static QUrl buildSearchUrl(const FgisSearchParams& params);

signals:
    void statusMessage(const QString& message);
    void searchFinished(int requestId, const QList<FgisVriResult>& results,
                        int total, const QString& error);

private:
    void runQuery(const QUrl& url, int requestId);
    void enrichOwnersAndFinish(int requestId, QList<FgisVriResult> results, int total);
    void openVriCard(const QString& vriId);
    static QString valueToString(const QJsonValue& value);
    static QString extractMiOwner(const QJsonObject& item);
    static QList<FgisVriResult> parseItems(const QJsonObject& root, int* total);

    QNetworkAccessManager* m_network;
};
