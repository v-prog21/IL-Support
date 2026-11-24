#include "fgiswindow.h"

#include "devicedetaildialog.h"
#include "deviceutils.h"
#include "fgissearchdialog.h"
#include "settingsmanager.h"

#include <QCloseEvent>
#include <QColor>
#include <QDateTime>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <climits>

namespace {

QString normalizedNumber(const QString& value)
{
    return value.simplified().toCaseFolded();
}

QString valueOrDash(const QString& value, const QString& dash = QStringLiteral("—"))
{
    const QString trimmed = value.trimmed();
    return trimmed.isEmpty() ? dash : trimmed;
}

/// Заполнен ли номер пригодным для запроса значением (не пусто и не прочерк).
bool usableNumber(const QString& value)
{
    const QString trimmed = value.trimmed();
    return !trimmed.isEmpty() && trimmed != QLatin1String("-")
        && trimmed != QLatin1String("—");
}

QColor remainingColor(int days)
{
    if (days < 0)
        return QColor(QStringLiteral("#b91c1c"));
    if (days <= 7)
        return QColor(QStringLiteral("#b45309"));
    return QColor(QStringLiteral("#047857"));
}

QString remainingText(const Device& device)
{
    const int days = DeviceUtils::daysLeft(device.latestEnd);
    if (days == INT_MIN)
        return QStringLiteral("Нет данных");
    if (days < 0)
        return QStringLiteral("Просрочена (%1 дн.)").arg(-days);
    if (days == 0)
        return QStringLiteral("Сегодня");
    return QStringLiteral("%1 дн.").arg(days);
}

} // namespace

FgisWindow::FgisWindow(QWidget* parent)
    : QDialog(parent)
    , m_repo(SettingsManager::instance().devicesDbPath())
    , m_client(new FgisClient(this))
{
    setWindowTitle(QStringLiteral("ФГИС «Аршин» — обновление поверок"));
    setAttribute(Qt::WA_DeleteOnClose, true);
    resize(1200, 760);
    setMinimumSize(940, 600);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(10);

    // --- Заголовок -------------------------------------------------------
    auto* title = new QLabel(QStringLiteral("ФГИС «Аршин»"));
    title->setObjectName(QStringLiteral("sectionTitle"));
    root->addWidget(title);

    auto* hint = new QLabel(QStringLiteral(
        "В окно попадают приборы, у которых поверка просрочена или истекает "
        "менее чем через неделю. «Обновить» последовательно запрашивает "
        "последнюю поверку в ФГИС «Аршин»; приборы, уже отмеченные синим "
        "«Обновлено», повторно не проверяются."));
    hint->setWordWrap(true);
    hint->setObjectName(QStringLiteral("muted"));
    root->addWidget(hint);

    // --- Панель действий ------------------------------------------------
    auto* actions = new QHBoxLayout;
    actions->setSpacing(8);

    m_searchButton = new QPushButton(QStringLiteral("Поиск"));
    m_searchButton->setObjectName(QStringLiteral("btnSecondary"));
    m_searchButton->setToolTip(
        QStringLiteral("Атрибутивный поиск поверок через API ФГИС «Аршин»"));

    m_updateButton = new QPushButton(QStringLiteral("Обновить"));
    m_updateButton->setToolTip(
        QStringLiteral("Последовательно проверить в ФГИС приборы без синего индикатора"));

    m_mdbButton = new QPushButton(QStringLiteral("Обновить из MDB"));
    m_mdbButton->setObjectName(QStringLiteral("btnSecondary"));
    m_mdbButton->setToolTip(QStringLiteral(
        "Перечитать файл MDB: отметки ФГИС сбрасываются, список пересобирается "
        "по свежим данным MDB"));

    m_cardButton = new QPushButton(QStringLiteral("Открыть карточку"));
    m_cardButton->setObjectName(QStringLiteral("btnSecondary"));
    m_cardButton->setToolTip(QStringLiteral("Открыть карточку поверки в ФГИС «Аршин»"));
    m_cardButton->setEnabled(false);

    m_detailsButton = new QPushButton(QStringLiteral("Сведения"));
    m_detailsButton->setObjectName(QStringLiteral("btnSecondary"));
    m_detailsButton->setEnabled(false);

    auto* closeButton = new QPushButton(QStringLiteral("Закрыть"));
    closeButton->setObjectName(QStringLiteral("btnSecondary"));

    actions->addWidget(m_searchButton);
    actions->addWidget(m_updateButton);
    actions->addWidget(m_mdbButton);
    actions->addWidget(m_cardButton);
    actions->addWidget(m_detailsButton);
    actions->addStretch(1);
    actions->addWidget(closeButton);
    root->addLayout(actions);

    // --- Прогресс и сводка ----------------------------------------------
    auto* progressRow = new QHBoxLayout;
    progressRow->setSpacing(10);
    m_progress = new QProgressBar;
    m_progress->setRange(0, 1);
    m_progress->setValue(0);
    m_progress->setTextVisible(false);
    m_progress->setVisible(false);
    m_summaryLabel = new QLabel;
    m_summaryLabel->setObjectName(QStringLiteral("muted"));
    progressRow->addWidget(m_progress, 1);
    progressRow->addWidget(m_summaryLabel, 0);
    root->addLayout(progressRow);

    // --- Таблица приборов -----------------------------------------------
    m_table = new QTableWidget;
    m_table->setColumnCount(8);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("№"),
        QStringLiteral("Прибор"),
        QStringLiteral("Заводской №"),
        QStringLiteral("Рег. №"),
        QStringLiteral("Поверка до (MDB)"),
        QStringLiteral("Осталось"),
        QStringLiteral("ФГИС"),
        QStringLiteral("Проверено")
    });
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->setShowGrid(false);
    m_table->setWordWrap(false);
    m_table->verticalHeader()->setVisible(false);
    m_table->verticalHeader()->setDefaultSectionSize(34);
    m_table->horizontalHeader()->setHighlightSections(false);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(6, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(7, QHeaderView::ResizeToContents);
    root->addWidget(m_table, 1);

    // --- Карточка выбранного прибора ------------------------------------
    auto* card = new QFrame;
    card->setObjectName(QStringLiteral("fgisCard"));
    auto* cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(14, 12, 14, 12);
    m_detailsLabel = new QLabel;
    m_detailsLabel->setTextFormat(Qt::RichText);
    m_detailsLabel->setWordWrap(true);
    m_detailsLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_detailsLabel->setText(QStringLiteral(
        "<span style='color:#64748b;'>Выберите прибор в таблице, чтобы увидеть "
        "сведения о поверке и результате проверки ФГИС.</span>"));
    cardLayout->addWidget(m_detailsLabel);
    root->addWidget(card);

    // --- Статус ----------------------------------------------------------
    m_statusLabel = new QLabel(QStringLiteral("Готово."));
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setObjectName(QStringLiteral("muted"));
    root->addWidget(m_statusLabel);

    connect(m_table, &QTableWidget::itemSelectionChanged, this,
            &FgisWindow::updateDetails);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int, int) {
        if (m_cardButton->isEnabled())
            openSelectedCard();
        else
            showSelectedDetails();
    });
    connect(m_searchButton, &QPushButton::clicked, this, &FgisWindow::openSearch);
    connect(m_updateButton, &QPushButton::clicked, this, &FgisWindow::startBulkUpdate);
    connect(m_mdbButton, &QPushButton::clicked, this, [this] {
        emit requestMdbImport();
    });
    connect(m_cardButton, &QPushButton::clicked, this, &FgisWindow::openSelectedCard);
    connect(m_detailsButton, &QPushButton::clicked, this, &FgisWindow::showSelectedDetails);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::close);
    connect(m_client, &FgisClient::statusMessage, this, &FgisWindow::statusMessage);
    connect(m_client, &FgisClient::searchFinished, this,
            &FgisWindow::handleSearchFinished);

    reload();
}

FgisWindow::~FgisWindow()
{
    m_running = false;
}

void FgisWindow::reload()
{
    // Данные пересобираются по MDB: незавершённая проверка ФГИС больше не
    // актуальна, её результаты не должны возвращать сброшенные отметки.
    if (m_running) {
        m_running = false;
        m_stopRequested = false;
        m_activeRequestId = -1;
        m_updateButton->setText(QStringLiteral("Обновить"));
        m_progress->setVisible(false);
        m_statusLabel->setText(
            QStringLiteral("Список пересобран по данным MDB."));
    }

    QString keepId;
    if (const Device* current = selectedDevice())
        keepId = current->id;

    QList<Device> all = m_repo.loadDevices();
    m_devices.clear();
    m_devices.reserve(all.size());

    for (const Device& device : all) {
        if (device.fgisHasUpdate || DeviceUtils::expiresSoon(device.latestEnd, 7))
            m_devices << device;
    }

    std::stable_sort(m_devices.begin(), m_devices.end(),
                     [](const Device& a, const Device& b) {
                         if (a.fgisHasUpdate != b.fgisHasUpdate)
                             return a.fgisHasUpdate;
                         const QDate da = DeviceUtils::parseDate(a.latestEnd);
                         const QDate db = DeviceUtils::parseDate(b.latestEnd);
                         if (da.isValid() != db.isValid())
                             return da.isValid();
                         if (da.isValid() && da != db)
                             return da < db;
                         return a.name.toCaseFolded() < b.name.toCaseFolded();
                     });

    refreshTable(keepId);
    updateSummary();
}

void FgisWindow::refreshTable(const QString& keepId)
{
    const QSignalBlocker blocker(m_table);
    m_table->setRowCount(0);

    int row = 0;
    for (const Device& device : m_devices) {
        m_table->insertRow(row);

        auto* num = new QTableWidgetItem(QString::number(row + 1));
        num->setTextAlignment(Qt::AlignCenter);
        m_table->setItem(row, 0, num);

        auto* name = new QTableWidgetItem(valueOrDash(device.name, QStringLiteral("Без названия")));
        name->setToolTip(valueOrDash(device.name, QStringLiteral("Без названия")));
        m_table->setItem(row, 1, name);

        auto* factory = new QTableWidgetItem(valueOrDash(device.factoryNum));
        factory->setTextAlignment(Qt::AlignCenter);
        m_table->setItem(row, 2, factory);

        auto* reg = new QTableWidgetItem(valueOrDash(device.regNum));
        reg->setTextAlignment(Qt::AlignCenter);
        m_table->setItem(row, 3, reg);

        auto* end = new QTableWidgetItem(DeviceUtils::formatDateRu(device.latestEnd));
        end->setTextAlignment(Qt::AlignCenter);
        m_table->setItem(row, 4, end);

        const int days = DeviceUtils::daysLeft(device.latestEnd);
        auto* remaining = new QTableWidgetItem(remainingText(device));
        remaining->setTextAlignment(Qt::AlignCenter);
        remaining->setForeground(remainingColor(days));
        if (days == INT_MIN)
            remaining->setForeground(QColor(QStringLiteral("#64748b")));
        m_table->setItem(row, 5, remaining);

        auto* fgis = new QTableWidgetItem(
            device.fgisHasUpdate ? QStringLiteral("Обновлено") : QStringLiteral("—"));
        fgis->setTextAlignment(Qt::AlignCenter);
        if (device.fgisHasUpdate) {
            fgis->setForeground(QColor(QStringLiteral("#1d4ed8")));
            fgis->setBackground(QColor(QStringLiteral("#dbeafe")));
            QFont font = fgis->font();
            font.setBold(true);
            fgis->setFont(font);
            fgis->setToolTip(QStringLiteral(
                "Найдена новая поверка %1. Обновлено: %2.")
                .arg(DeviceUtils::formatDateRu(device.fgisNewBegin),
                     valueOrDash(device.fgisUpdateAt)));
        } else {
            fgis->setForeground(QColor(QStringLiteral("#94a3b8")));
        }
        m_table->setItem(row, 6, fgis);

        auto* checked = new QTableWidgetItem(valueOrDash(device.fgisCheckedAt));
        checked->setTextAlignment(Qt::AlignCenter);
        m_table->setItem(row, 7, checked);

        ++row;
    }

    if (!keepId.isEmpty()) {
        const int target = rowForDeviceId(keepId);
        if (target >= 0) {
            m_table->selectRow(target);
            m_table->scrollToItem(m_table->item(target, 0));
        }
    }
    if (m_table->currentRow() < 0 && m_table->rowCount() > 0)
        m_table->selectRow(0);

    updateDetails();
}

void FgisWindow::updateSummary()
{
    int updates = 0;
    for (const Device& device : m_devices) {
        if (device.fgisHasUpdate)
            ++updates;
    }

    m_summaryLabel->setText(QStringLiteral("В списке: %1 · с новой поверкой: %2")
                                .arg(m_devices.size())
                                .arg(updates));
}

const Device* FgisWindow::selectedDevice() const
{
    if (!m_table)
        return nullptr;
    const int row = m_table->currentRow();
    if (row < 0 || row >= m_devices.size())
        return nullptr;
    return &m_devices.at(row);
}

int FgisWindow::rowForDeviceId(const QString& id) const
{
    if (id.isEmpty())
        return -1;
    for (int row = 0; row < m_devices.size(); ++row) {
        if (m_devices.at(row).id == id)
            return row;
    }
    return -1;
}

QString FgisWindow::storedLatestOrg(const QString& deviceId)
{
    const QList<DeviceTest> tests = m_repo.testsForDevice(deviceId);
    for (const DeviceTest& test : tests) {
        if (!test.orgReg.trimmed().isEmpty())
            return test.orgReg;
    }
    return {};
}

void FgisWindow::updateDetails()
{
    const Device* device = selectedDevice();
    if (!device) {
        m_detailsLabel->setText(QStringLiteral(
            "<span style='color:#64748b;'>Выберите прибор в таблице, чтобы увидеть "
            "сведения о поверке и результате проверки ФГИС.</span>"));
        m_cardButton->setEnabled(false);
        m_detailsButton->setEnabled(false);
        return;
    }

    QStringList lines;
    lines << QStringLiteral("<b>%1</b>")
                 .arg(valueOrDash(device->name, QStringLiteral("Без названия"))
                          .toHtmlEscaped());

    QStringList ids;
    if (!device->factoryNum.trimmed().isEmpty())
        ids << QStringLiteral("Зав. № %1").arg(device->factoryNum.toHtmlEscaped());
    if (!device->regNum.trimmed().isEmpty())
        ids << QStringLiteral("Рег. № %1").arg(device->regNum.toHtmlEscaped());
    if (!ids.isEmpty())
        lines << QStringLiteral("<span style='color:#64748b;'>%1</span>")
                     .arg(ids.join(QStringLiteral("  ·  ")));

    lines << QStringLiteral("Поверка по MDB: %1 — %2 (%3)")
                 .arg(DeviceUtils::formatDateRu(device->latestBegin),
                      DeviceUtils::formatDateRu(device->latestEnd),
                      remainingText(*device));

    if (device->fgisHasUpdate) {
        lines << QStringLiteral(
            "<span style='color:#1d4ed8;'><b>Найдена новая поверка в ФГИС «Аршин»</b>"
            " — в MDB ещё не внесена</span>");
        lines << QStringLiteral("Дата поверки: <b>%1</b>, действует до <b>%2</b>")
                     .arg(DeviceUtils::formatDateRu(device->fgisNewBegin),
                          DeviceUtils::formatDateRu(device->fgisNewEnd));
        lines << QStringLiteral("Документ: %1")
                     .arg(valueOrDash(device->fgisNewDoc).toHtmlEscaped());
        lines << QStringLiteral("Организация: %1")
                     .arg(valueOrDash(device->fgisNewOrg).toHtmlEscaped());
        lines << QStringLiteral("vri_id: %1  ·  Обнаружено: %2")
                     .arg(valueOrDash(device->fgisVriId).toHtmlEscaped(),
                          valueOrDash(device->fgisUpdateAt).toHtmlEscaped());
    } else if (!device->fgisCheckedAt.trimmed().isEmpty()) {
        lines << QStringLiteral(
            "Последняя проверка ФГИС: <b>%1</b>. Новой поверки не найдено.")
                     .arg(device->fgisCheckedAt.toHtmlEscaped());
    } else {
        lines << QStringLiteral(
            "<span style='color:#64748b;'>Проверка в ФГИС ещё не выполнялась.</span>");
    }

    m_detailsLabel->setText(lines.join(QStringLiteral("<br>")));
    m_cardButton->setEnabled(!device->fgisVriId.trimmed().isEmpty());
    m_detailsButton->setEnabled(true);
}

void FgisWindow::openSearch()
{
    FgisSearchDialog dialog(this);
    if (const Device* device = selectedDevice()) {
        dialog.prefill(device->factoryNum, device->regNum);
    }
    dialog.exec();
}

void FgisWindow::openSelectedCard()
{
    const Device* device = selectedDevice();
    if (!device)
        return;

    const QString vriId = device->fgisVriId.trimmed();
    if (!vriId.isEmpty()) {
        m_client->openVerification(vriId);
        return;
    }

    const QList<DeviceTest> tests = m_repo.testsForDevice(device->id);
    for (const DeviceTest& test : tests) {
        if (!test.vriId.trimmed().isEmpty()) {
            m_client->openVerification(test.vriId);
            return;
        }
        if (!test.numDoc.trimmed().isEmpty()) {
            m_client->openVerification(QString(), test.numDoc);
            return;
        }
    }

    m_statusLabel->setText(QStringLiteral(
        "Для этого прибора нет карточки поверки в ФГИС «Аршин»."));
}

void FgisWindow::showSelectedDetails()
{
    const Device* device = selectedDevice();
    if (!device)
        return;

    const QList<DeviceTest> tests = m_repo.testsForDevice(device->id);
    DeviceDetailDialog dialog(*device, tests, this);
    connect(&dialog, &DeviceDetailDialog::fgisRequested, m_client,
            &FgisClient::openVerification);
    dialog.exec();
}

void FgisWindow::startBulkUpdate()
{
    if (m_running) {
        stopBulkUpdate();
        return;
    }

    m_queue.clear();
    m_queueIndex = 0;
    m_checkedCount = 0;
    m_updatedCount = 0;
    m_failedCount = 0;
    m_stopRequested = false;

    for (const Device& device : m_devices) {
        if (device.fgisHasUpdate)
            continue;
        // Для однозначного поиска нужны заводской и регистрационный номера:
        // по одному номеру ФГИС вернёт все приборы этого типа.
        if (!usableNumber(device.factoryNum) || !usableNumber(device.regNum))
            continue;
        m_queue << device.id;
    }

    if (m_queue.isEmpty()) {
        m_statusLabel->setText(QStringLiteral(
            "Нет приборов для обновления: у всех уже есть новая поверка "
            "или не заполнены заводской и регистрационный номера."));
        return;
    }

    m_running = true;
    m_activeRequestId = -1;
    m_updateButton->setText(QStringLiteral("Остановить"));
    m_progress->setRange(0, m_queue.size());
    m_progress->setValue(0);
    m_progress->setVisible(true);
    m_statusLabel->setText(QStringLiteral(
        "Проверяю приборы в ФГИС «Аршин»: %1 из %2…").arg(1).arg(m_queue.size()));
    sendNextRequest();
}

void FgisWindow::stopBulkUpdate()
{
    if (!m_running)
        return;
    m_stopRequested = true;
    m_updateButton->setText(QStringLiteral("Останавливаю…"));
    m_statusLabel->setText(QStringLiteral(
        "Останавливаю после завершения текущего запроса…"));
}

void FgisWindow::sendNextRequest()
{
    if (!m_running)
        return;

    if (m_stopRequested) {
        finishBulkUpdate(QStringLiteral("Обновление остановлено пользователем."));
        return;
    }

    if (m_queueIndex >= m_queue.size()) {
        finishBulkUpdate();
        return;
    }

    const int row = rowForDeviceId(m_queue.at(m_queueIndex));
    if (row < 0) {
        ++m_queueIndex;
        QTimer::singleShot(0, this, &FgisWindow::sendNextRequest);
        return;
    }

    const Device& device = m_devices.at(row);
    if (!usableNumber(device.factoryNum) || !usableNumber(device.regNum)) {
        ++m_queueIndex;
        QTimer::singleShot(0, this, &FgisWindow::sendNextRequest);
        return;
    }

    m_currentCheckedAt =
        QDateTime::currentDateTime().toString(QStringLiteral("dd.MM.yyyy HH:mm"));
    m_activeRequestId = ++m_requestId;

    m_statusLabel->setText(QStringLiteral(
        "Проверяю %1 из %2: %3 (зав. № %4)…")
        .arg(m_queueIndex + 1)
        .arg(m_queue.size())
        .arg(valueOrDash(device.name, QStringLiteral("Без названия")),
             valueOrDash(device.factoryNum)));

    m_client->fetchLatest(device.factoryNum, device.regNum, device.latestBegin,
                          m_activeRequestId);
}

void FgisWindow::finishBulkUpdate(const QString& reason)
{
    m_running = false;
    m_activeRequestId = -1;
    m_stopRequested = false;
    m_updateButton->setText(QStringLiteral("Обновить"));
    m_progress->setVisible(false);

    const int processed = m_checkedCount + m_updatedCount + m_failedCount;
    QString text = QStringLiteral(
        "Обработано приборов: %1. Новых поверок: %2. Без изменений: %3. Ошибок: %4.")
        .arg(processed)
        .arg(m_updatedCount)
        .arg(m_checkedCount)
        .arg(m_failedCount);
    if (!reason.trimmed().isEmpty())
        text = reason + QStringLiteral(" ") + text;
    m_statusLabel->setText(text);

    emit devicesChanged();
    reload();
}

void FgisWindow::handleSearchFinished(int requestId,
                                      const QList<FgisVriResult>& results,
                                      int total, const QString& error)
{
    Q_UNUSED(total)
    if (!m_running || requestId != m_activeRequestId)
        return;

    const int row = rowForDeviceId(m_queue.value(m_queueIndex));
    if (row >= 0) {
        const Device device = m_devices.at(row);
        if (!error.trimmed().isEmpty()) {
            ++m_failedCount;
            m_statusLabel->setText(QStringLiteral(
                "Прибор «%1»: ошибка запроса — %2")
                .arg(valueOrDash(device.name, QStringLiteral("Без названия")),
                     error));
        } else {
            applyResults(device, results);
        }
    }

    ++m_queueIndex;
    m_progress->setValue(m_queueIndex);
    QTimer::singleShot(0, this, &FgisWindow::sendNextRequest);
}

void FgisWindow::applyResults(const Device& device,
                              const QList<FgisVriResult>& results)
{
    QList<FgisVriResult> candidates = results;

    // Отбрасываем записи с другим заводским номером, если API вернул лишнее.
    const QString factory = normalizedNumber(device.factoryNum);
    if (!factory.isEmpty()) {
        QList<FgisVriResult> exact;
        for (const FgisVriResult& result : candidates) {
            if (normalizedNumber(result.miNumber) == factory)
                exact << result;
        }
        if (!exact.isEmpty())
            candidates = exact;
    }

    const QString stored = !device.latestBegin.trimmed().isEmpty()
                               ? device.latestBegin
                               : device.latestEnd;

    // При нескольких записях предпочитаем поверки лаборатории «Территория
    // безопасности», затем — той же организации, что и последняя поверка по
    // базе; иначе берём самую свежую запись. Аннулированные не учитываются.
    const FgisVriResult latest =
        chooseLatestVerification(candidates, stored, storedLatestOrg(device.id));

    if (latest.vriId.trimmed().isEmpty()
        || DeviceUtils::compareVerificationDates(latest.verificationDate, stored) <= 0) {
        m_repo.markFgisChecked(device.id, m_currentCheckedAt);
        ++m_checkedCount;
        m_statusLabel->setText(QStringLiteral(
            "Прибор «%1»: новой поверки нет (последняя по базе — %2).")
            .arg(valueOrDash(device.name, QStringLiteral("Без названия")),
                 DeviceUtils::formatDateRu(stored)));
        return;
    }

    QString applyError;
    if (!m_repo.markFgisUpdate(device.id, latest.vriId, latest.orgTitle,
                               latest.verificationDate, latest.validDate,
                               latest.resultDocnum, m_currentCheckedAt, &applyError)) {
        ++m_failedCount;
        m_statusLabel->setText(QStringLiteral(
            "Прибор «%1»: не удалось сохранить отметку ФГИС — %2")
            .arg(valueOrDash(device.name, QStringLiteral("Без названия")),
                 applyError));
        return;
    }

    ++m_updatedCount;

    // Обновляем строку сразу, не дожидаясь перезагрузки всего списка.
    // Даты последней поверки остаются прежними: единственный источник
    // данных — MDB, отметка ФГИС только подсвечивает прибор.
    const int row = rowForDeviceId(device.id);
    if (row >= 0) {
        Device& current = m_devices[row];
        current.fgisCheckedAt = m_currentCheckedAt;
        current.fgisUpdateAt = m_currentCheckedAt;
        current.fgisHasUpdate = true;
        current.fgisVriId = latest.vriId;
        current.fgisNewBegin = latest.verificationDate;
        current.fgisNewEnd = latest.validDate;
        current.fgisNewDoc = latest.resultDocnum;
        current.fgisNewOrg = latest.orgTitle;
    }
    refreshTable(device.id);
    updateSummary();

    m_statusLabel->setText(QStringLiteral(
        "Прибор «%1»: новая поверка от %2 (действует до %3), %4. "
        "Данные MDB не изменены — отметка сохранится до обновления из MDB.")
        .arg(valueOrDash(device.name, QStringLiteral("Без названия")),
             DeviceUtils::formatDateRu(latest.verificationDate),
             DeviceUtils::formatDateRu(latest.validDate),
             valueOrDash(latest.orgTitle)));
}

void FgisWindow::closeEvent(QCloseEvent* event)
{
    if (m_running) {
        m_stopRequested = true;
        m_running = false;
        emit devicesChanged();
    }
    QDialog::closeEvent(event);
}
