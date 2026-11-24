#include "devicedetaildialog.h"

#include "deviceutils.h"

#include <QDesktopServices>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSizePolicy>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace {

QString valueOrDash(const QString& value, const QString& dash = QStringLiteral("—"))
{
    const QString trimmed = value.trimmed();
    return trimmed.isEmpty() ? dash : trimmed;
}

QLabel* makeFieldLabel(const QString& text)
{
    auto* label = new QLabel(text);
    label->setObjectName(QStringLiteral("deviceDetailFieldLabel"));
    return label;
}

QLabel* makeValueLabel(const QString& text, const QString& objectName = QStringLiteral("deviceDetailValue"))
{
    auto* label = new QLabel(text);
    label->setObjectName(objectName);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    return label;
}

QFrame* makeCard(const QString& objectName = QStringLiteral("deviceDetailCard"))
{
    auto* card = new QFrame;
    card->setObjectName(objectName);
    card->setFrameShape(QFrame::NoFrame);
    return card;
}

QString statusBadgeStyle(DeviceUtils::IndicatorBucket bucket)
{
    const QColor fg = DeviceUtils::indicatorColor(bucket);
    const QColor bg = DeviceUtils::indicatorBackground(bucket);
    return QStringLiteral(
               "QLabel { color: %1; background-color: %2; border-radius: 10px; "
               "padding: 4px 12px; font-weight: 700; font-size: 9pt; }")
        .arg(fg.name(), bg.name());
}

} // namespace

DeviceDetailDialog::DeviceDetailDialog(const Device& device, const QList<DeviceTest>& tests,
                                       QWidget* parent)
    : QDialog(parent)
    , m_tests(tests)
{
    setWindowTitle(QStringLiteral("Сведения о приборе"));
    setModal(true);
    resize(960, 680);
    setMinimumSize(760, 520);
    setObjectName(QStringLiteral("deviceDetailDialog"));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(24, 20, 24, 20);
    root->setSpacing(14);

    // --- Шапка -----------------------------------------------------------
    auto* headerCard = makeCard(QStringLiteral("deviceDetailHeader"));
    auto* headerLayout = new QHBoxLayout(headerCard);
    headerLayout->setContentsMargins(20, 18, 20, 18);
    headerLayout->setSpacing(16);

    auto* titleCol = new QVBoxLayout;
    titleCol->setSpacing(4);

    const QString displayName = device.name.trimmed().isEmpty()
                                    ? QStringLiteral("Без названия")
                                    : device.name.trimmed();
    auto* title = new QLabel(displayName);
    title->setObjectName(QStringLiteral("deviceDetailTitle"));
    title->setWordWrap(true);
    title->setTextInteractionFlags(Qt::TextSelectableByMouse);
    title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    title->setMinimumWidth(100);
    titleCol->addWidget(title);

    auto* subtitle = new QLabel(QStringLiteral("Рег. № %1  •  Зав. № %2")
                                    .arg(valueOrDash(device.regNum),
                                         valueOrDash(device.factoryNum)));
    subtitle->setObjectName(QStringLiteral("deviceDetailSubtitle"));
    subtitle->setTextInteractionFlags(Qt::TextSelectableByMouse);
    subtitle->setWordWrap(true);
    subtitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    titleCol->addWidget(subtitle);

    headerLayout->addLayout(titleCol, 1);

    const auto bucket = DeviceUtils::bucket(device.active, device.latestEnd);
    auto* statusBadge = new QLabel(DeviceUtils::indicatorText(bucket));
    statusBadge->setAlignment(Qt::AlignCenter);
    statusBadge->setStyleSheet(statusBadgeStyle(bucket));
    statusBadge->setToolTip(DeviceUtils::indicatorTooltip(device.active, device.latestEnd));
    headerLayout->addWidget(statusBadge, 0, Qt::AlignTop | Qt::AlignRight);

    root->addWidget(headerCard);

    // --- Карточка сведений -----------------------------------------------
    auto* infoCard = makeCard();
    auto* infoLayout = new QVBoxLayout(infoCard);
    infoLayout->setContentsMargins(20, 16, 20, 16);
    infoLayout->setSpacing(12);

    auto* infoTitle = new QLabel(QStringLiteral("Основные сведения"));
    infoTitle->setObjectName(QStringLiteral("deviceDetailSectionTitle"));
    infoLayout->addWidget(infoTitle);

    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(24);
    grid->setVerticalSpacing(12);
    grid->setContentsMargins(0, 0, 0, 0);

    int row = 0;
    auto addField = [&](const QString& label, const QString& value, int column, int colSpan = 1) {
        auto* field = new QVBoxLayout;
        field->setSpacing(2);
        field->addWidget(makeFieldLabel(label));
        field->addWidget(makeValueLabel(value));
        grid->addLayout(field, row, column, 1, colSpan);
    };

    addField(QStringLiteral("Название"), displayName, 0, 2);
    ++row;
    addField(QStringLiteral("Регистрационный номер"), valueOrDash(device.regNum), 0);
    addField(QStringLiteral("Заводской номер"), valueOrDash(device.factoryNum), 1);
    ++row;
    addField(QStringLiteral("Факторы поверки"), DeviceUtils::decodeFactors(device.facIds), 0, 2);
    ++row;
    addField(QStringLiteral("Пределы погрешности"), valueOrDash(device.siErr), 0);
    addField(QStringLiteral("Последняя поверка"),
             device.latestEnd.trimmed().isEmpty()
                 ? QStringLiteral("Нет данных")
                 : DeviceUtils::formatDateRu(device.latestEnd),
             1);
    ++row;
    addField(QStringLiteral("Условия эксплуатации"), valueOrDash(device.dopFld3), 0);
    addField(QStringLiteral("Статус поверки"),
             DeviceUtils::indicatorTooltip(device.active, device.latestEnd), 1);
    ++row;

    const QString fgisSummary = device.fgisHasUpdate
        ? QStringLiteral("Есть поверка от %1 (в MDB ещё не внесена)")
              .arg(DeviceUtils::formatDateRu(device.fgisNewBegin))
        : (device.fgisCheckedAt.trimmed().isEmpty()
               ? QStringLiteral("Проверка не выполнялась")
               : QStringLiteral("Новой поверки нет"));
    addField(QStringLiteral("ФГИС «Аршин»"), fgisSummary, 0);
    addField(QStringLiteral("Проверено в ФГИС"),
             valueOrDash(device.fgisCheckedAt, QStringLiteral("—")), 1);

    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(1, 1);
    infoLayout->addLayout(grid);
    root->addWidget(infoCard);

    // --- История поверок -------------------------------------------------
    auto* testsCard = makeCard();
    auto* testsLayout = new QVBoxLayout(testsCard);
    testsLayout->setContentsMargins(20, 16, 20, 16);
    testsLayout->setSpacing(10);

    auto* testsHeader = new QHBoxLayout;
    testsHeader->setContentsMargins(0, 0, 0, 0);
    auto* testsTitle = new QLabel(QStringLiteral("История поверок"));
    testsTitle->setObjectName(QStringLiteral("deviceDetailSectionTitle"));
    testsHeader->addWidget(testsTitle);
    testsHeader->addStretch();
    auto* testsCount = new QLabel(QStringLiteral("%1 записей").arg(tests.size()));
    testsCount->setObjectName(QStringLiteral("deviceDetailMuted"));
    testsHeader->addWidget(testsCount);
    testsLayout->addLayout(testsHeader);

    m_testsTable = new QTableWidget(tests.size(), 4);
    m_testsTable->setObjectName(QStringLiteral("deviceDetailTable"));
    m_testsTable->setHorizontalHeaderLabels({
        QStringLiteral("Орган поверитель"),
        QStringLiteral("Номер документа"),
        QStringLiteral("Дата начала"),
        QStringLiteral("Дата окончания")
    });
    m_testsTable->verticalHeader()->setVisible(false);
    m_testsTable->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    m_testsTable->verticalHeader()->setDefaultSectionSize(38);
    m_testsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_testsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_testsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_testsTable->setAlternatingRowColors(true);
    m_testsTable->setShowGrid(false);
    m_testsTable->setFrameShape(QFrame::NoFrame);
    m_testsTable->horizontalHeader()->setHighlightSections(false);
    m_testsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_testsTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_testsTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_testsTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);

    for (int i = 0; i < tests.size(); ++i) {
        const DeviceTest& t = tests.at(i);

        auto* org = new QTableWidgetItem(valueOrDash(t.orgReg));
        org->setToolTip(t.orgReg);
        auto* doc = new QTableWidgetItem(valueOrDash(t.numDoc));
        doc->setData(Qt::UserRole, t.numDoc);

        m_testsTable->setItem(i, 0, org);
        m_testsTable->setItem(i, 1, doc);
        m_testsTable->setItem(i, 2, new QTableWidgetItem(DeviceUtils::formatDateRu(t.beginDate)));
        m_testsTable->setItem(i, 3, new QTableWidgetItem(DeviceUtils::formatDateRu(t.endDate)));
    }
    testsLayout->addWidget(m_testsTable, 1);

    auto* linkHint = new QLabel(
        QStringLiteral("История поверок ведётся по MDB. Выберите строку и нажмите "
                       "«Открыть во ФГИС «Аршин»» — откроется карточка поверки."));
    linkHint->setObjectName(QStringLiteral("deviceDetailMuted"));
    linkHint->setWordWrap(true);
    testsLayout->addWidget(linkHint);
    root->addWidget(testsCard, 1);

    // --- Кнопки ----------------------------------------------------------
    auto* buttons = new QHBoxLayout;
    buttons->setContentsMargins(0, 4, 0, 0);
    buttons->setSpacing(10);
    auto* fgisButton = new QPushButton(QStringLiteral("Открыть во ФГИС «Аршин»"));
    fgisButton->setObjectName(QStringLiteral("btnPrimary"));

    const bool hasDocument = std::any_of(
        tests.begin(), tests.end(),
        [](const DeviceTest& test) {
            return !test.vriId.trimmed().isEmpty() || !test.numDoc.trimmed().isEmpty();
        });
    fgisButton->setEnabled(hasDocument || !device.fgisVriId.trimmed().isEmpty());

    auto* closeButton = new QPushButton(QStringLiteral("Закрыть"));
    closeButton->setObjectName(QStringLiteral("btnSecondary"));
    closeButton->setDefault(true);

    buttons->addWidget(fgisButton);
    buttons->addStretch();
    buttons->addWidget(closeButton);
    root->addLayout(buttons);

    connect(fgisButton, &QPushButton::clicked, this, [this, device] {
        QString vriId;
        QString numDoc;

        const int rowIndex = selectedTestIndex();
        if (rowIndex >= 0 && rowIndex < m_tests.size()) {
            vriId = m_tests.at(rowIndex).vriId.trimmed();
            numDoc = m_tests.at(rowIndex).numDoc.trimmed();
        }

        if (vriId.isEmpty() && numDoc.isEmpty() && device.fgisHasUpdate) {
            vriId = device.fgisVriId.trimmed();
            numDoc = device.fgisNewDoc.trimmed();
        }

        if (!vriId.isEmpty()) {
            QDesktopServices::openUrl(QUrl(QStringLiteral("https://fgis.gost.ru/fundmetrology/cm/results/%1").arg(vriId)));
            return;
        }

        emit fgisRequested(QString(), numDoc);
    });
    connect(m_testsTable, &QTableWidget::itemDoubleClicked, fgisButton, &QPushButton::click);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
}

int DeviceDetailDialog::selectedTestIndex() const
{
    if (!m_testsTable)
        return -1;
    const QList<QTableWidgetItem*> selected = m_testsTable->selectedItems();
    if (selected.isEmpty())
        return -1;
    return selected.first()->row();
}
