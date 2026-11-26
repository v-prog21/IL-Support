#include "devicemodel.h"

#include "deviceutils.h"

#include <QApplication>
#include <QFontMetrics>
#include <QPainter>
#include <QStyle>
#include <QStyleOptionViewItem>

DeviceTableModel::DeviceTableModel(QObject* parent)
    : QAbstractTableModel(parent)
{
}

void DeviceTableModel::setDevices(const QList<Device>& devices)
{
    beginResetModel();
    m_devices = devices;
    rebuildCache();
    endResetModel();
}

void DeviceTableModel::rebuildCache()
{
    m_cache.resize(m_devices.size());
    for (int i = 0; i < m_devices.size(); ++i) {
        const Device& d = m_devices.at(i);
        RowCache& c = m_cache[i];

        c.bucket = DeviceUtils::bucket(d.active, d.latestEnd);
        c.fgisHasUpdate = d.fgisHasUpdate;
        c.inventory = d.inventoryNum.trimmed();
        c.name = d.name.trimmed().isEmpty() ? QStringLiteral("Без названия") : d.name.trimmed();
        c.factory = d.factoryNum.trimmed().isEmpty() ? QStringLiteral("—") : d.factoryNum.trimmed();

        if (!d.latestBegin.isEmpty() && !d.latestEnd.isEmpty()) {
            c.verification = QStringLiteral("%1 — %2")
                                 .arg(DeviceUtils::formatDateRu(d.latestBegin),
                                      DeviceUtils::formatDateRu(d.latestEnd));
        } else if (!d.latestBegin.isEmpty()) {
            c.verification = DeviceUtils::formatDateRu(d.latestBegin) + QStringLiteral(" —");
        } else if (!d.latestEnd.isEmpty()) {
            c.verification = QStringLiteral("— ") + DeviceUtils::formatDateRu(d.latestEnd);
        } else {
            c.verification = QStringLiteral("Нет данных");
        }

        c.statusText = DeviceUtils::indicatorText(c.bucket);
        c.sortName = c.name.toLower();
        c.sortFactory = d.factoryNum.trimmed().toLower();
        c.sortInventory = c.inventory.toLower();
        c.filterText = QStringLiteral("%1 %2 %3 %4 %5")
                           .arg(c.inventory, c.name, d.factoryNum, d.regNum, d.id)
                           .toLower();

        QStringList lines;
        lines << QStringLiteral("<b>%1</b>").arg(c.name.toHtmlEscaped());
        if (!c.inventory.isEmpty())
            lines << QStringLiteral("Инвентарный номер: %1").arg(c.inventory.toHtmlEscaped());
        const QString reg = d.regNum.trimmed();
        if (!reg.isEmpty())
            lines << QStringLiteral("Рег. номер: %1").arg(reg.toHtmlEscaped());
        if (c.factory != QStringLiteral("—"))
            lines << QStringLiteral("Заводской номер: %1").arg(c.factory.toHtmlEscaped());
        lines << QStringLiteral("Поверка: %1").arg(c.verification.toHtmlEscaped());
        lines << QStringLiteral("Статус: %1").arg(DeviceUtils::indicatorTooltip(d.active, d.latestEnd));
        if (d.fgisHasUpdate) {
            lines << QStringLiteral(
                "<span style='color:#1d4ed8;'>ФГИС: новая поверка от %1</span>")
                         .arg(DeviceUtils::formatDateRu(d.fgisNewBegin).toHtmlEscaped());
        } else if (!d.fgisCheckedAt.trimmed().isEmpty()) {
            lines << QStringLiteral("ФГИС: проверено %1").arg(d.fgisCheckedAt.trimmed().toHtmlEscaped());
        }
        lines << QStringLiteral("<i>Двойной клик — подробные сведения</i>");
        c.tooltip = lines.join(QStringLiteral("<br>"));
    }
}

Device DeviceTableModel::deviceAt(int row) const
{
    if (row < 0 || row >= m_devices.size())
        return {};
    return m_devices.at(row);
}

int DeviceTableModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : m_devices.size();
}

int DeviceTableModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : ColCount;
}

QVariant DeviceTableModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_devices.size())
        return {};

    const int row = index.row();
    const Device& d = m_devices.at(row);
    const RowCache& c = m_cache.at(row);

    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case ColNum:          return c.inventory.isEmpty() ? QStringLiteral("—") : c.inventory;
        case ColName:         return c.name;
        case ColFactory:      return c.factory;
        case ColVerification: return c.verification;
        case ColIndicator:    return DeviceUtils::indicatorShort(c.bucket);
        }
        break;

    case Qt::TextAlignmentRole:
        switch (index.column()) {
        case ColNum:
        case ColFactory:
        case ColVerification:
        case ColIndicator:
            return int(Qt::AlignCenter);
        default:
            return int(Qt::AlignVCenter | Qt::AlignLeft);
        }

    case Qt::ToolTipRole:
        return c.tooltip;

    case Qt::ForegroundRole:
        if (index.column() == ColVerification) {
            if (c.bucket == DeviceUtils::Expired)
                return QColor(QStringLiteral("#b91c1c"));
            if (c.bucket == DeviceUtils::Expiring)
                return QColor(QStringLiteral("#b45309"));
        }
        if (index.column() == ColFactory && c.factory == QStringLiteral("—"))
            return QColor(QStringLiteral("#94a3b8"));
        if (index.column() == ColNum && c.inventory.isEmpty())
            return QColor(QStringLiteral("#94a3b8"));
        break;

    case SortRole:
        switch (index.column()) {
        case ColNum: {
            bool ok = false;
            const qlonglong numeric = c.inventory.toLongLong(&ok);
            if (ok)
                return QVariant(numeric);
            return c.sortInventory.isEmpty() ? QStringLiteral("\uffff") : c.sortInventory;
        }
        case ColName:
            return c.sortName;
        case ColFactory:
            return c.sortFactory;
        case ColVerification:
            return d.latestEnd;
        case ColIndicator:
            return int(c.bucket);
        }
        break;

    case FilterRole:
        return c.filterText;

    case BucketRole:
        return int(c.bucket);

    case StatusTextRole:
        return c.statusText;

    case FgisUpdatedRole:
        return c.fgisHasUpdate;

    case DeviceIdRole:
        return d.id;

    default:
        break;
    }

    return {};
}

QVariant DeviceTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};

    switch (section) {
    case ColNum:          return QStringLiteral("Инв. №");
    case ColName:         return QStringLiteral("Название");
    case ColFactory:      return QStringLiteral("Заводской номер");
    case ColVerification: return QStringLiteral("Действие поверки");
    case ColIndicator:    return QStringLiteral("Индикатор");
    default:              return {};
    }
}

// =====================================================================
//  Прокси-модель: поиск, фильтр по статусу, нумерация после сортировки
// =====================================================================
DeviceFilterProxyModel::DeviceFilterProxyModel(QObject* parent)
    : QSortFilterProxyModel(parent)
{
    setDynamicSortFilter(true);
    setSortRole(DeviceTableModel::SortRole);
    setFilterRole(DeviceTableModel::FilterRole);
    setFilterCaseSensitivity(Qt::CaseInsensitive);
}

void DeviceFilterProxyModel::setSearchText(const QString& text)
{
    const QString normalized = text.trimmed().toLower();
    if (m_search == normalized)
        return;
    m_search = normalized;
    invalidateFilter();
}

void DeviceFilterProxyModel::setStatusFilter(int bucket)
{
    if (m_statusFilter == bucket)
        return;
    m_statusFilter = bucket;
    invalidateFilter();
}

QVariant DeviceFilterProxyModel::data(const QModelIndex& index, int role) const
{
    return QSortFilterProxyModel::data(index, role);
}

bool DeviceFilterProxyModel::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const
{
    const QModelIndex idx = sourceModel()->index(sourceRow, 0, sourceParent);
    if (!idx.isValid())
        return false;

    if (!m_search.isEmpty()) {
        const QString haystack = idx.data(DeviceTableModel::FilterRole).toString();
        if (!haystack.contains(m_search))
            return false;
    }

    if (m_statusFilter >= 0) {
        const int bucket = idx.data(DeviceTableModel::BucketRole).toInt();
        if (bucket != m_statusFilter)
            return false;
    }

    return true;
}

// =====================================================================
//  Отрисовка индикатора в виде цветного «бейджа»
// =====================================================================
DeviceStatusDelegate::DeviceStatusDelegate(QObject* parent)
    : QStyledItemDelegate(parent)
{
}

void DeviceStatusDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option,
                                const QModelIndex& index) const
{
    QStyleOptionViewItem opt(option);
    initStyleOption(&opt, index);
    opt.text.clear();

    if (QStyle* style = opt.widget ? opt.widget->style() : QApplication::style())
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);

    const int bucket = index.data(DeviceTableModel::BucketRole).toInt();
    const bool updated = index.data(DeviceTableModel::FgisUpdatedRole).toBool();
    const QString text = updated
                             ? QStringLiteral("Обновлено")
                             : index.data(DeviceTableModel::StatusTextRole).toString();
    const QColor fg = updated
                         ? QColor(QStringLiteral("#1d4ed8"))
                         : DeviceUtils::indicatorColor(
                               static_cast<DeviceUtils::IndicatorBucket>(bucket));
    const QColor bg = updated
                          ? QColor(QStringLiteral("#dbeafe"))
                          : DeviceUtils::indicatorBackground(
                                static_cast<DeviceUtils::IndicatorBucket>(bucket));

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    QFont font = opt.font;
    if (font.pointSizeF() > 0)
        font.setPointSizeF(font.pointSizeF() * 0.92);
    font.setWeight(QFont::DemiBold);
    painter->setFont(font);

    const QFontMetrics fm = painter->fontMetrics();
    const int w = qMin(opt.rect.width() - 14, fm.horizontalAdvance(text) + 26);
    const int h = 24;
    const QRect badge(opt.rect.center().x() - w / 2, opt.rect.center().y() - h / 2, w, h);

    painter->setPen(Qt::NoPen);
    painter->setBrush(bg);
    painter->drawRoundedRect(badge, h / 2.0, h / 2.0);

    painter->setPen(fg);
    painter->drawText(badge, Qt::AlignCenter, text);
    painter->restore();
}

QSize DeviceStatusDelegate::sizeHint(const QStyleOptionViewItem& option,
                                     const QModelIndex& index) const
{
    QSize size = QStyledItemDelegate::sizeHint(option, index);
    size.setWidth(qMax(size.width(), 132));
    return size;
}
