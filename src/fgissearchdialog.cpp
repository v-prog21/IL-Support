#include "fgissearchdialog.h"

#include "deviceutils.h"

#include <QApplication>
#include <QDate>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace {

QString nonEmpty(const QString& value, const QString& fallback = QStringLiteral("—"))
{
    const QString trimmed = value.trimmed();
    return trimmed.isEmpty() ? fallback : trimmed;
}

bool isLabResult(const FgisVriResult& result)
{
    return DeviceUtils::isOurLab(result.orgTitle);
}

} // namespace

FgisSearchDialog::FgisSearchDialog(QWidget* parent)
    : QDialog(parent)
    , m_client(new FgisClient(this))
{
    setWindowTitle(QStringLiteral("Поиск в ФГИС «Аршин»"));
    resize(1120, 660);
    setMinimumSize(900, 520);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(10);

    auto* hint = new QLabel(QStringLiteral(
        "Атрибутивный поиск через публичный API ФГИС «Аршин» (eapi/vri). "
        "Результаты сортируются по дате поверки: сверху — самая последняя."));
    hint->setWordWrap(true);
    hint->setObjectName(QStringLiteral("muted"));
    root->addWidget(hint);

    auto* paramsBox = new QGroupBox(QStringLiteral("Параметры поиска"));
    auto* grid = new QGridLayout(paramsBox);
    grid->setContentsMargins(14, 22, 14, 12);
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(8);

    auto addField = [grid](int row, int column, const QString& caption, QWidget* field) {
        auto* label = new QLabel(caption);
        label->setObjectName(QStringLiteral("muted"));
        grid->addWidget(label, row, column * 2, Qt::AlignRight | Qt::AlignVCenter);
        grid->addWidget(field, row, column * 2 + 1);
    };

    m_miNumber = new QLineEdit;
    m_miNumber->setPlaceholderText(QStringLiteral("Заводской / серийный номер"));
    m_miNumber->setClearButtonEnabled(true);
    m_mitNumber = new QLineEdit;
    m_mitNumber->setPlaceholderText(QStringLiteral("Например: 28354-10"));
    m_mitNumber->setClearButtonEnabled(true);

    m_docnum = new QLineEdit;
    m_docnum->setPlaceholderText(QStringLiteral("Номер свидетельства / извещения"));
    m_docnum->setClearButtonEnabled(true);
    m_orgTitle = new QLineEdit;
    m_orgTitle->setPlaceholderText(QStringLiteral("Наименование организации-поверителя"));
    m_orgTitle->setClearButtonEnabled(true);

    m_dateFrom = new QLineEdit;
    m_dateFrom->setPlaceholderText(QStringLiteral("ГГГГ-ММ-ДД"));
    m_dateTo = new QLineEdit;
    m_dateTo->setPlaceholderText(QStringLiteral("ГГГГ-ММ-ДД"));

    m_rows = new QSpinBox;
    m_rows->setRange(1, 100);
    m_rows->setValue(50);
    m_rows->setToolTip(QStringLiteral("Сколько записей запросить у ФГИС (максимум 100)"));

    addField(0, 0, QStringLiteral("Заводской №:"), m_miNumber);
    addField(0, 1, QStringLiteral("Рег. № типа СИ:"), m_mitNumber);
    addField(1, 0, QStringLiteral("Номер документа:"), m_docnum);
    addField(1, 1, QStringLiteral("Организация:"), m_orgTitle);
    addField(2, 0, QStringLiteral("Дата поверки с:"), m_dateFrom);
    addField(2, 1, QStringLiteral("по:"), m_dateTo);

    auto* rowsRow = new QWidget;
    auto* rowsLayout = new QHBoxLayout(rowsRow);
    rowsLayout->setContentsMargins(0, 0, 0, 0);
    rowsLayout->setSpacing(8);
    rowsLayout->addWidget(m_rows);
    rowsLayout->addWidget(new QLabel(QStringLiteral("записей")));
    rowsLayout->addStretch(1);
    grid->addWidget(rowsRow, 3, 2, 1, 2);

    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(3, 1);
    root->addWidget(paramsBox);

    auto* actionRow = new QHBoxLayout;
    actionRow->setSpacing(8);
    m_searchButton = new QPushButton(QStringLiteral("Поиск"));
    m_searchButton->setDefault(true);
    m_openButton = new QPushButton(QStringLiteral("Открыть карточку"));
    m_openButton->setObjectName(QStringLiteral("btnSecondary"));
    m_openButton->setEnabled(false);
    auto* closeButton = new QPushButton(QStringLiteral("Закрыть"));
    closeButton->setObjectName(QStringLiteral("btnSecondary"));

    actionRow->addWidget(m_searchButton);
    actionRow->addWidget(m_openButton);
    actionRow->addStretch(1);
    actionRow->addWidget(closeButton);
    root->addLayout(actionRow);

    m_statusLabel = new QLabel(QStringLiteral(
        "Заполните известные параметры и нажмите «Поиск»."));
    m_statusLabel->setWordWrap(true);
    root->addWidget(m_statusLabel);

    m_table = new QTableWidget;
    m_table->setColumnCount(9);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("№"),
        QStringLiteral("Заводской №"),
        QStringLiteral("Рег. №"),
        QStringLiteral("Дата поверки"),
        QStringLiteral("Действует до"),
        QStringLiteral("Документ"),
        QStringLiteral("Организация"),
        QStringLiteral("Лаборатория"),
        QStringLiteral("vri_id")
    });
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->setSortingEnabled(false);
    m_table->verticalHeader()->setVisible(false);
    m_table->verticalHeader()->setDefaultSectionSize(32);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(6, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(7, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(8, QHeaderView::ResizeToContents);
    root->addWidget(m_table, 1);

    connect(m_searchButton, &QPushButton::clicked, this, &FgisSearchDialog::startSearch);
    connect(m_openButton, &QPushButton::clicked, this, &FgisSearchDialog::openSelected);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_table, &QTableWidget::cellDoubleClicked, this,
            [this](int, int) { openSelected(); });
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] {
        m_openButton->setEnabled(m_table->currentRow() >= 0
                                 && m_table->currentRow() < m_results.size());
    });
    connect(m_miNumber, &QLineEdit::returnPressed, this, &FgisSearchDialog::startSearch);
    connect(m_mitNumber, &QLineEdit::returnPressed, this, &FgisSearchDialog::startSearch);
    connect(m_docnum, &QLineEdit::returnPressed, this, &FgisSearchDialog::startSearch);
    connect(m_client, &FgisClient::searchFinished, this, &FgisSearchDialog::onSearchFinished);
}

void FgisSearchDialog::prefill(const QString& miNumber, const QString& mitNumber,
                               const QString& docnum)
{
    m_miNumber->setText(miNumber.trimmed());
    m_mitNumber->setText(mitNumber.trimmed());
    if (!docnum.trimmed().isEmpty())
        m_docnum->setText(docnum.trimmed());
    m_miNumber->setFocus();
}

void FgisSearchDialog::startSearch()
{
    if (m_loading)
        return;

    FgisSearchParams params;
    params.miNumber = m_miNumber->text();
    params.mitNumber = m_mitNumber->text();
    params.resultDocnum = m_docnum->text();
    params.searchText = m_orgTitle->text();
    params.rows = m_rows->value();
    params.sortByVerificationDateDesc = true;

    const QString fromText = m_dateFrom->text().trimmed();
    const QString toText = m_dateTo->text().trimmed();
    if (!fromText.isEmpty()) {
        const QDate date = DeviceUtils::parseDate(fromText);
        if (!date.isValid()) {
            m_statusLabel->setText(QStringLiteral(
                "Дата «с» указана неверно. Используйте формат ГГГГ-ММ-ДД."));
            return;
        }
        params.verificationDateStart = date.toString(Qt::ISODate);
    }
    if (!toText.isEmpty()) {
        const QDate date = DeviceUtils::parseDate(toText);
        if (!date.isValid()) {
            m_statusLabel->setText(QStringLiteral(
                "Дата «по» указана неверно. Используйте формат ГГГГ-ММ-ДД."));
            return;
        }
        params.verificationDateEnd = date.toString(Qt::ISODate);
    }

    if (params.isEmpty()) {
        m_statusLabel->setText(QStringLiteral(
            "Задайте хотя бы один параметр: заводской номер, рег. номер, "
            "документ, организацию или даты поверки."));
        return;
    }

    m_loading = true;
    m_searchButton->setEnabled(false);
    m_openButton->setEnabled(false);
    m_results.clear();
    m_table->setRowCount(0);
    m_statusLabel->setText(QStringLiteral("Выполняю поиск в ФГИС «Аршин»…"));
    QApplication::setOverrideCursor(Qt::BusyCursor);

    ++m_requestId;
    m_client->searchAttributes(params, m_requestId);
}

void FgisSearchDialog::onSearchFinished(int requestId,
                                        const QList<FgisVriResult>& results,
                                        int total, const QString& error)
{
    if (requestId != m_requestId)
        return;

    QApplication::restoreOverrideCursor();
    m_loading = false;
    m_searchButton->setEnabled(true);

    if (!error.trimmed().isEmpty()) {
        m_statusLabel->setText(QStringLiteral("Не удалось выполнить поиск: %1").arg(error));
        return;
    }

    populate(results);

    if (results.isEmpty()) {
        m_statusLabel->setText(QStringLiteral(
            "Ничего не найдено. Проверьте номера или расширьте диапазон дат."));
        return;
    }

    const FgisVriResult& latest = m_results.first();
    const QString latestDate = DeviceUtils::formatDateRu(latest.verificationDate);
    const bool lab = isLabResult(latest);

    QString text = QStringLiteral(
        "Найдено записей: %1 (показано %2). Последняя поверка: <b>%3</b> — %4.")
        .arg(total)
        .arg(m_results.size())
        .arg(latestDate,
             lab ? QStringLiteral("«Территория безопасности»")
                 : QStringLiteral("лаборатория не подтверждена"));

    const int labCount = int(std::count_if(
        m_results.cbegin(), m_results.cend(), isLabResult));
    if (labCount > 0 && !lab) {
        text += QStringLiteral(
            " Среди результатов есть карточки «Территория безопасности»: %1.")
            .arg(labCount);
    }
    m_statusLabel->setText(text);
}

void FgisSearchDialog::populate(const QList<FgisVriResult>& results)
{
    m_results = results;

    std::stable_sort(m_results.begin(), m_results.end(),
                     [](const FgisVriResult& a, const FgisVriResult& b) {
                         const int byDate = DeviceUtils::compareVerificationDates(
                             a.verificationDate, b.verificationDate);
                         if (byDate != 0)
                             return byDate > 0;
                         return a.vriId > b.vriId;
                     });

    m_table->setRowCount(0);
    for (const FgisVriResult& item : m_results) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);

        m_table->setItem(row, 0, new QTableWidgetItem(QString::number(row + 1)));
        m_table->setItem(row, 1, new QTableWidgetItem(nonEmpty(item.miNumber)));
        m_table->setItem(row, 2, new QTableWidgetItem(nonEmpty(item.mitNumber)));
        m_table->setItem(row, 3,
                         new QTableWidgetItem(DeviceUtils::formatDateRu(item.verificationDate)));
        m_table->setItem(row, 4,
                         new QTableWidgetItem(DeviceUtils::formatDateRu(item.validDate)));
        m_table->setItem(row, 5, new QTableWidgetItem(nonEmpty(item.resultDocnum)));
        m_table->setItem(row, 6, new QTableWidgetItem(nonEmpty(item.orgTitle)));
        m_table->setItem(row, 7, new QTableWidgetItem(
                                     isLabResult(item)
                                         ? QStringLiteral("Территория безопасности")
                                         : QStringLiteral("—")));
        m_table->setItem(row, 8, new QTableWidgetItem(item.vriId));

        const QString tip = QStringLiteral("Прямая карточка: %1")
                                .arg(FgisClient::directCardUrl(item.vriId));
        for (int column = 0; column < m_table->columnCount(); ++column) {
            if (QTableWidgetItem* cell = m_table->item(row, column))
                cell->setToolTip(tip);
        }

        if (isLabResult(item)) {
            if (QTableWidgetItem* cell = m_table->item(row, 7)) {
                cell->setForeground(QColor(QStringLiteral("#1d4ed8")));
                QFont font = cell->font();
                font.setBold(true);
                cell->setFont(font);
            }
        }

        if (!item.applicability) {
            for (int column = 0; column < m_table->columnCount(); ++column) {
                if (QTableWidgetItem* cell = m_table->item(row, column)) {
                    cell->setForeground(QColor(QStringLiteral("#94a3b8")));
                    cell->setToolTip(tip + QStringLiteral("\nСведения о поверке аннулированы."));
                }
            }
        }
    }

    if (!m_results.isEmpty()) {
        selectRecommendedRow();
    }
    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setSectionResizeMode(6, QHeaderView::Stretch);
}

void FgisSearchDialog::selectRecommendedRow()
{
    if (m_results.isEmpty())
        return;

    // При нескольких результатах предпочитаем самую свежую поверку,
    // выполненную лабораторией «Территория безопасности».
    int chosen = 0;
    for (int row = 0; row < m_results.size(); ++row) {
        if (isLabResult(m_results.at(row))) {
            chosen = row;
            break;
        }
    }

    m_table->selectRow(chosen);
    m_table->scrollToItem(m_table->item(chosen, 0));
    m_openButton->setEnabled(true);
}

void FgisSearchDialog::openSelected()
{
    const int row = m_table->currentRow();
    if (row < 0 || row >= m_results.size())
        return;

    const FgisVriResult& item = m_results.at(row);
    m_client->openVerification(item.vriId, item.resultDocnum);
    m_statusLabel->setText(QStringLiteral(
        "Открыта карточка поверки %1.").arg(item.vriId));
}
