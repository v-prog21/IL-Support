#include "fgisclient.h"

#include "deviceutils.h"

#include <QDesktopServices>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QUrlQuery>

#include <memory>

namespace {

constexpr const char* kApiUrl = "https://fgis.gost.ru/fundmetrology/eapi/vri";

} // namespace

FgisClient::FgisClient(QObject* parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
{
}

FgisVriResult chooseLatestVerification(const QList<FgisVriResult>& candidates,
                                       const QString& storedDate,
                                       const QString& storedOrg)
{
    QList<FgisVriResult> active;
    active.reserve(candidates.size());
    for (const FgisVriResult& item : candidates) {
        if (item.applicability)
            active << item;
    }
    if (active.isEmpty())
        return {};

    QList<FgisVriResult> pool = active;
    if (active.size() > 1) {
        QList<FgisVriResult> lab;
        QList<FgisVriResult> sameOrg;
        for (const FgisVriResult& item : active) {
            if (DeviceUtils::compareVerificationDates(item.verificationDate, storedDate) <= 0)
                continue;
            if (DeviceUtils::isOurLab(item.miOwner))
                lab << item;
            else if (DeviceUtils::sameOrganization(item.orgTitle, storedOrg))
                sameOrg << item;
        }
        if (!lab.isEmpty())
            pool = lab;
        else if (!sameOrg.isEmpty())
            pool = sameOrg;
    }

    FgisVriResult latest;
    bool haveLatest = false;
    for (const FgisVriResult& item : pool) {
        if (!haveLatest) {
            latest = item;
            haveLatest = true;
            continue;
        }
        const int byDate =
            DeviceUtils::compareVerificationDates(item.verificationDate, latest.verificationDate);
        if (byDate > 0
            || (byDate == 0 && DeviceUtils::isOurLab(item.miOwner)
                && !DeviceUtils::isOurLab(latest.miOwner))) {
            latest = item;
        }
    }
    return latest;
}

QString FgisClient::valueToString(const QJsonValue& value)
{
    if (value.isString())
        return value.toString();
    if (value.isDouble())
        return QString::number(value.toVariant().toLongLong());
    if (value.isBool())
        return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    if (value.isObject()) {
        const QJsonObject o = value.toObject();
        if (o.contains(QStringLiteral("value")))
            return valueToString(o.value(QStringLiteral("value")));
        if (o.contains(QStringLiteral("title")))
            return valueToString(o.value(QStringLiteral("title")));
    }
    return {};
}

QString FgisClient::extractMiOwner(const QJsonObject& item)
{
    auto pick = [](const QJsonObject& o, const char* key) {
        return FgisClient::valueToString(o.value(QLatin1String(key))).trimmed();
    };

    QString owner = pick(item, "mi_owner");
    if (owner.isEmpty())
        owner = pick(item, "miOwner");
    if (owner.isEmpty())
        owner = pick(item, "owner");

    if (owner.isEmpty()) {
        const QJsonObject miInfo = item.value(QStringLiteral("miInfo")).toObject();
        const QJsonObject single = miInfo.value(QStringLiteral("singleMI")).toObject();
        owner = pick(single, "miOwner");
        if (owner.isEmpty())
            owner = pick(single, "mi_owner");
        if (owner.isEmpty())
            owner = pick(single, "owner");
        if (owner.isEmpty()) {
            const QJsonObject party = single.value(QStringLiteral("partyMI")).toObject();
            owner = pick(party, "miOwner");
            if (owner.isEmpty())
                owner = pick(party, "mi_owner");
            if (owner.isEmpty())
                owner = pick(party, "owner");
        }
        if (owner.isEmpty()) {
            const QJsonObject eta = miInfo.value(QStringLiteral("etaMI")).toObject();
            owner = pick(eta, "miOwner");
            if (owner.isEmpty())
                owner = pick(eta, "mi_owner");
            if (owner.isEmpty())
                owner = pick(eta, "owner");
        }
    }

    // Некоторые ответы вкладывают сведения о СИ в vriInfo/mi_info.
    if (owner.isEmpty()) {
        const QJsonObject vriInfo = item.value(QStringLiteral("vriInfo")).toObject();
        owner = pick(vriInfo, "miOwner");
        if (owner.isEmpty())
            owner = pick(vriInfo, "mi_owner");
        if (owner.isEmpty()) {
            const QJsonObject miInfo = vriInfo.value(QStringLiteral("miInfo")).toObject();
            const QJsonObject single = miInfo.value(QStringLiteral("singleMI")).toObject();
            owner = pick(single, "miOwner");
            if (owner.isEmpty())
                owner = pick(single, "mi_owner");
        }
    }

    return owner;
}

QString FgisClient::directCardUrl(const QString& vriId)
{
    return QStringLiteral("https://fgis.gost.ru/fundmetrology/cm/results/%1")
        .arg(vriId.trimmed());
}

QList<FgisVriResult> FgisClient::parseItems(const QJsonObject& root, int* total)
{
    const QJsonObject result = root.value(QStringLiteral("result")).toObject();
    const QJsonArray items = result.value(QStringLiteral("items")).toArray();
    if (total)
        *total = result.value(QStringLiteral("count")).toInt(items.size());

    QList<FgisVriResult> results;
    results.reserve(items.size());

    for (const QJsonValue& value : items) {
        if (!value.isObject())
            continue;
        const QJsonObject o = value.toObject();

        FgisVriResult item;
        item.vriId = valueToString(o.value(QStringLiteral("vri_id"))).trimmed();
        if (item.vriId.isEmpty())
            item.vriId = valueToString(o.value(QStringLiteral("vriInfoId"))).trimmed();
        if (item.vriId.isEmpty())
            continue;

        item.miNumber = valueToString(o.value(QStringLiteral("mi_number"))).trimmed();
        item.mitNumber = valueToString(o.value(QStringLiteral("mit_number"))).trimmed();
        item.mitTitle = valueToString(o.value(QStringLiteral("mit_title"))).trimmed();
        item.mitNotation = valueToString(o.value(QStringLiteral("mit_notation"))).trimmed();
        item.miModification =
            valueToString(o.value(QStringLiteral("mi_modification"))).trimmed();
        item.resultDocnum =
            valueToString(o.value(QStringLiteral("result_docnum"))).trimmed();
        if (item.resultDocnum.isEmpty())
            item.resultDocnum = valueToString(o.value(QStringLiteral("applicible_docnum"))).trimmed();
        item.verificationDate =
            valueToString(o.value(QStringLiteral("verification_date"))).trimmed();
        item.validDate = valueToString(o.value(QStringLiteral("valid_date"))).trimmed();
        item.orgTitle = valueToString(o.value(QStringLiteral("org_title"))).trimmed();

        item.miOwner = extractMiOwner(o);

        const QJsonValue applicability = o.value(QStringLiteral("applicability"));
        item.applicability = applicability.isBool() ? applicability.toBool() : true;

        results << item;
    }

    return results;
}

void FgisClient::searchAttributes(const FgisSearchParams& params, int requestId)
{
    if (params.isEmpty()) {
        emit searchFinished(requestId, {}, 0,
                            QStringLiteral("Задайте хотя бы один параметр поиска."));
        return;
    }

    runQuery(buildSearchUrl(params), requestId);
}

QUrl FgisClient::buildSearchUrl(const FgisSearchParams& params)
{
    QUrl url(QString::fromLatin1(kApiUrl));
    QUrlQuery query;

    auto add = [&query](const char* name, const QString& value) {
        const QString text = value.trimmed();
        if (!text.isEmpty())
            query.addQueryItem(QString::fromLatin1(name), text);
    };

    add("search", params.searchText);
    add("mi_number", params.miNumber);
    add("mit_number", params.mitNumber);
    add("result_docnum", params.resultDocnum);
    add("verification_date_start", params.verificationDateStart);
    add("verification_date_end", params.verificationDateEnd);
    if (params.year > 0)
        add("year", QString::number(params.year));
    if (params.sortByVerificationDateDesc)
        add("sort", QStringLiteral("verification_date desc"));
    add("rows", QString::number(qBound(1, params.rows, 100)));
    add("start", QString::number(qMax(0, params.start)));

    url.setQuery(query);
    return url;
}

void FgisClient::fetchLatest(const QString& miNumber, const QString& mitNumber,
                             const QString& verificationDateStart, int requestId)
{
    FgisSearchParams params;
    params.miNumber = miNumber;
    params.mitNumber = mitNumber;
    params.verificationDateStart = verificationDateStart;
    params.rows = 100;
    params.sortByVerificationDateDesc = true;
    searchAttributes(params, requestId);
}

void FgisClient::runQuery(const QUrl& url, int requestId)
{
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("SupportIL/2.0"));
    request.setTransferTimeout(20000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply* reply = m_network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, requestId] {
        reply->deleteLater();

        if (reply->error() != QNetworkReply::NoError) {
            emit searchFinished(requestId, {}, 0, reply->errorString());
            return;
        }

        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray data = reply->readAll();
        QJsonParseError parseError{};
        const QJsonDocument json = QJsonDocument::fromJson(data, &parseError);

        if (status >= 400 || parseError.error != QJsonParseError::NoError
            || !json.isObject()) {
            QString message = reply->errorString();
            if (json.isObject()) {
                const QJsonObject root = json.object();
                for (const char* key : {"error", "message", "detail"}) {
                    const QString text =
                        valueToString(root.value(QLatin1String(key))).trimmed();
                    if (!text.isEmpty()) {
                        message = text;
                        break;
                    }
                }
            }
            if (message.trimmed().isEmpty() || message == QLatin1String("Unknown error"))
                message = QStringLiteral("ФГИС вернула ошибку HTTP %1.").arg(status);
            emit searchFinished(requestId, {}, 0, message);
            return;
        }

        int total = 0;
        const QList<FgisVriResult> results = parseItems(json.object(), &total);
        enrichOwnersAndFinish(requestId, results, total);
    });
}

void FgisClient::enrichOwnersAndFinish(int requestId, QList<FgisVriResult> results, int total)
{
    QList<int> missing;
    missing.reserve(results.size());
    for (int i = 0; i < results.size() && missing.size() < 30; ++i) {
        if (results.at(i).miOwner.trimmed().isEmpty()
            && !results.at(i).vriId.trimmed().isEmpty()) {
            missing << i;
        }
    }

    if (missing.isEmpty()) {
        emit searchFinished(requestId, results, total, QString());
        return;
    }

    auto pending = std::make_shared<int>(missing.size());
    auto sharedResults = std::make_shared<QList<FgisVriResult>>(results);

    for (int idx : missing) {
        const QString vriId = sharedResults->at(idx).vriId.trimmed();
        const QUrl url(QStringLiteral("https://fgis.gost.ru/fundmetrology/eapi/vri/%1").arg(vriId));
        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("SupportIL/2.0"));
        request.setTransferTimeout(15000);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                             QNetworkRequest::NoLessSafeRedirectPolicy);

        QNetworkReply* reply = m_network->get(request);
        connect(reply, &QNetworkReply::finished, this,
                [this, reply, requestId, total, pending, sharedResults, idx] {
            reply->deleteLater();

            if (reply->error() == QNetworkReply::NoError) {
                const QByteArray data = reply->readAll();
                QJsonParseError parseError{};
                const QJsonDocument json = QJsonDocument::fromJson(data, &parseError);
                if (parseError.error == QJsonParseError::NoError && json.isObject()) {
                    const QJsonObject root = json.object();
                    QJsonObject item = root.value(QStringLiteral("result")).toObject();
                    if (item.isEmpty())
                        item = root;
                    QString owner = extractMiOwner(item);
                    if (owner.isEmpty()) {
                        const QJsonObject nested = item.value(QStringLiteral("item")).toObject();
                        if (!nested.isEmpty())
                            owner = extractMiOwner(nested);
                    }
                    if (owner.isEmpty()) {
                        const QJsonObject vriInfo = item.value(QStringLiteral("vriInfo")).toObject();
                        if (!vriInfo.isEmpty())
                            owner = extractMiOwner(vriInfo);
                    }
                    if (!owner.isEmpty() && idx >= 0 && idx < sharedResults->size())
                        (*sharedResults)[idx].miOwner = owner;
                }
            }

            if (--(*pending) <= 0)
                emit searchFinished(requestId, *sharedResults, total, QString());
        });
    }
}

void FgisClient::openVerification(const QString& vriId, const QString& numDoc)
{
    const QString cardId = vriId.trimmed();
    if (!cardId.isEmpty()) {
        openVriCard(cardId);
        return;
    }

    const QString doc = numDoc.trimmed();
    if (doc.isEmpty()) {
        emit statusMessage(QStringLiteral(
            "У прибора нет ни vri_id, ни номера документа поверки."));
        return;
    }

    emit statusMessage(QStringLiteral("Ищу карточку поверки %1 в ФГИС «Аршин»…").arg(doc));

    FgisSearchParams params;
    params.resultDocnum = doc;
    params.rows = 20;
    params.sortByVerificationDateDesc = true;

    auto connection = std::make_shared<QMetaObject::Connection>();
    *connection = connect(
        this, &FgisClient::searchFinished, this,
        [this, connection, doc](int, const QList<FgisVriResult>& results, int,
                                const QString& error) {
            disconnect(*connection);

            if (!error.trimmed().isEmpty()) {
                emit statusMessage(QStringLiteral(
                    "Не удалось найти карточку поверки: %1").arg(error));
                return;
            }

            QString chosenId;
            for (const FgisVriResult& item : results) {
                if (item.vriId.isEmpty())
                    continue;
                if (item.resultDocnum.compare(doc, Qt::CaseInsensitive) == 0) {
                    chosenId = item.vriId;
                    break;
                }
                if (chosenId.isEmpty())
                    chosenId = item.vriId;
            }

            if (chosenId.isEmpty()) {
                emit statusMessage(QStringLiteral(
                    "Карточка поверки %1 в ФГИС «Аршин» не найдена.").arg(doc));
                return;
            }
            openVriCard(chosenId);
        });

    searchAttributes(params, -1);
}

void FgisClient::openVriCard(const QString& vriId)
{
    const QString id = vriId.trimmed();
    if (id.isEmpty()) {
        emit statusMessage(QStringLiteral("Не указан идентификатор карточки поверки."));
        return;
    }

    emit statusMessage(QStringLiteral("Открываю карточку поверки в ФГИС «Аршин»."));
    QDesktopServices::openUrl(QUrl(directCardUrl(id)));
}
