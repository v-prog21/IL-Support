#pragma once

#include <QColor>
#include <QDate>
#include <QString>
#include <QStringList>
#include <QVariant>

/// Общие помощники для работы с приборами: даты, факторы, индикаторы поверки.
namespace DeviceUtils {

enum IndicatorBucket {
    Expired  = 0,   // поверка истекла
    Expiring = 1,   // истекает в ближайшие 30 дней
    Valid    = 2,   // поверка действует
    Unknown  = 3    // нет данных о поверке
};

QDate parseDate(const QString& raw);
QString normalizeDate(const QVariant& value);
QString formatDateRu(const QString& raw);

QString decodeFactors(const QString& facIds);
QString factorName(int id);

IndicatorBucket bucket(bool active, const QString& endDate);
int daysLeft(const QString& endDate);

/// Входит ли прибор в список наблюдения ФГИС: поверка истекает в ближайшие
/// `days` дней (по умолчанию 7) или уже просрочена.
bool expiresSoon(const QString& endDate, int days = 7);

/// Принадлежит ли название организации/владельца лаборатории
/// «Территория безопасности». Проверяются оба слова в любом регистре и порядке,
/// допускаются лишние слова.
bool isOurLab(const QString& orgTitle);

/// Совпадают ли названия организаций с точностью до регистра, кавычек
/// («ёлочки», обычные, типографские) и лишних пробелов.
bool sameOrganization(const QString& left, const QString& right);

/// Сравнение дат поверок. Возвращает >0, если `candidate` новее `stored`,
/// 0 — даты совпадают, <0 — кандидат старее или не распознан.
int compareVerificationDates(const QString& candidate, const QString& stored);

QString indicatorShort(IndicatorBucket bucket);
QString indicatorText(IndicatorBucket bucket);
QString indicatorTooltip(bool active, const QString& endDate);
QColor indicatorColor(IndicatorBucket bucket);
QColor indicatorBackground(IndicatorBucket bucket);

} // namespace DeviceUtils
