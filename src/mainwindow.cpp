#include "mainwindow.h"

#include "deviceswidget.h"
#include "settingsmanager.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QTabWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace {

QFrame* makeHLine()
{
    auto* line = new QFrame;
    line->setFrameShape(QFrame::HLine);
    line->setObjectName(QStringLiteral("hline"));
    return line;
}

} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("Support IL"));
    resize(1280, 820);
    setMinimumSize(980, 680);

    auto* central = new QWidget;
    auto* root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    root->addWidget(buildHeaderBar());

    m_tabs = new QTabWidget;
    m_tabs->setObjectName(QStringLiteral("mainTabs"));
    m_tabs->setDocumentMode(true);

    m_devicesWidget = new DevicesWidget;
    m_tipsTab = buildTipsTab();
    m_settingsTab = buildSettingsTab();

    m_tabs->addTab(m_devicesWidget, QStringLiteral("Приборы"));
    m_tabs->addTab(m_tipsTab, QStringLiteral("Фишки"));
    m_tabs->addTab(m_settingsTab, QStringLiteral("Настройки"));

    connect(m_tabs, &QTabWidget::currentChanged, this, &MainWindow::onTabChanged);

    connect(m_devicesWidget, &DevicesWidget::requestSettings, this, [this] {
        m_tabs->setCurrentWidget(m_settingsTab);
    });
    connect(m_devicesWidget, &DevicesWidget::statusMessage, this, [this](const QString& msg) {
        statusBar()->showMessage(msg, 6000);
    });

    root->addWidget(m_tabs, 1);
    setCentralWidget(central);

    refreshTips();
    updateSettingsInfo();
    updateHeaderStatus();
    statusBar()->showMessage(QStringLiteral("Готово"));
}

QWidget* MainWindow::buildHeaderBar()
{
    auto* bar = new QWidget;
    bar->setObjectName(QStringLiteral("headerBar"));
    bar->setFixedHeight(52);

    auto* layout = new QHBoxLayout(bar);
    layout->setContentsMargins(18, 0, 18, 0);
    layout->setSpacing(12);

    auto* title = new QLabel(QStringLiteral("Support IL"));
    title->setObjectName(QStringLiteral("headerTitle"));
    layout->addWidget(title);

    layout->addStretch(1);

    m_headerStatusLabel = new QLabel;
    m_headerStatusLabel->setObjectName(QStringLiteral("headerMeta"));
    layout->addWidget(m_headerStatusLabel);

    return bar;
}

QWidget* MainWindow::buildTipsTab()
{
    auto* tab = new QWidget;
    auto* layout = new QVBoxLayout(tab);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(10);

    auto* title = new QLabel(QStringLiteral("Фишки"));
    title->setObjectName(QStringLiteral("sectionTitle"));
    layout->addWidget(title);

    m_tipsList = new QListWidget(tab);
    m_tipsList->setObjectName(QStringLiteral("linkList"));
    m_tipsList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tipsList->setAlternatingRowColors(false);
    m_tipsList->setSpacing(2);
    layout->addWidget(m_tipsList, 1);

    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    m_addTipButton = new QPushButton(QStringLiteral("Добавить ссылку"), tab);
    m_editTipButton = new QPushButton(QStringLiteral("Изменить"), tab);
    m_removeTipButton = new QPushButton(QStringLiteral("Удалить"), tab);
    m_openTipButton = new QPushButton(QStringLiteral("Открыть"), tab);
    m_editTipButton->setObjectName(QStringLiteral("btnSecondary"));
    m_removeTipButton->setObjectName(QStringLiteral("btnSecondary"));
    m_openTipButton->setObjectName(QStringLiteral("btnSecondary"));
    buttons->addWidget(m_addTipButton);
    buttons->addWidget(m_editTipButton);
    buttons->addWidget(m_removeTipButton);
    buttons->addStretch();
    buttons->addWidget(m_openTipButton);
    layout->addLayout(buttons);

    const auto updateButtons = [this]() {
        const bool hasSelection = m_tipsList && m_tipsList->currentItem() != nullptr;
        const bool hasPath = !tipsFilePath().isEmpty();
        m_editTipButton->setEnabled(hasSelection && hasPath);
        m_removeTipButton->setEnabled(hasSelection && hasPath);
        m_openTipButton->setEnabled(hasSelection);
        m_addTipButton->setEnabled(hasPath);
    };

    const auto openCurrent = [this]() {
        QListWidgetItem* item = m_tipsList->currentItem();
        if (!item)
            return;
        const QString urlText = item->data(Qt::UserRole + 1).toString().trimmed();
        if (urlText.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("Ссылка"),
                                     QStringLiteral("У этой записи нет URL."));
            return;
        }
        const QUrl url = QUrl::fromUserInput(urlText);
        if (!url.isValid()) {
            QMessageBox::warning(this, QStringLiteral("Ссылка"),
                                 QStringLiteral("Некорректный URL:\n%1").arg(urlText));
            return;
        }
        QDesktopServices::openUrl(url);
    };

    connect(m_tipsList, &QListWidget::itemSelectionChanged, tab, updateButtons);
    connect(m_tipsList, &QListWidget::itemDoubleClicked, tab, [openCurrent](QListWidgetItem*) {
        openCurrent();
    });

    connect(m_addTipButton, &QPushButton::clicked, tab, [this, updateButtons]() {
        if (tipsFilePath().isEmpty()) {
            QMessageBox::information(this, QStringLiteral("Фишки"),
                                     QStringLiteral("Сначала выберите папку фишек в настройках."));
            return;
        }

        bool okTitle = false;
        const QString titleText = QInputDialog::getText(
                                      this, QStringLiteral("Добавить ссылку"),
                                      QStringLiteral("Название:"),
                                      QLineEdit::Normal, QString(), &okTitle)
                                      .trimmed();
        if (!okTitle)
            return;
        bool okUrl = false;
        const QString urlText = QInputDialog::getText(
                                    this, QStringLiteral("Добавить ссылку"),
                                    QStringLiteral("URL или путь:"),
                                    QLineEdit::Normal, QStringLiteral("https://"), &okUrl)
                                    .trimmed();
        if (!okUrl)
            return;
        if (titleText.isEmpty() && urlText.isEmpty())
            return;

        const QString display = titleText.isEmpty() ? urlText : titleText;
        auto* item = new QListWidgetItem(display, m_tipsList);
        item->setData(Qt::UserRole, titleText);
        item->setData(Qt::UserRole + 1, urlText);
        item->setToolTip(urlText.isEmpty() ? display : urlText);
        m_tipsList->setCurrentItem(item);
        saveTips();
        updateButtons();
    });

    connect(m_editTipButton, &QPushButton::clicked, tab, [this]() {
        if (tipsFilePath().isEmpty())
            return;
        QListWidgetItem* item = m_tipsList->currentItem();
        if (!item)
            return;
        bool okTitle = false;
        const QString currentTitle = item->data(Qt::UserRole).toString();
        const QString titleText = QInputDialog::getText(
                                      this, QStringLiteral("Изменить ссылку"),
                                      QStringLiteral("Название:"),
                                      QLineEdit::Normal, currentTitle, &okTitle)
                                      .trimmed();
        if (!okTitle)
            return;
        bool okUrl = false;
        const QString currentUrl = item->data(Qt::UserRole + 1).toString();
        const QString urlText = QInputDialog::getText(
                                    this, QStringLiteral("Изменить ссылку"),
                                    QStringLiteral("URL или путь:"),
                                    QLineEdit::Normal, currentUrl, &okUrl)
                                    .trimmed();
        if (!okUrl)
            return;

        const QString display = titleText.isEmpty() ? urlText : titleText;
        item->setText(display);
        item->setData(Qt::UserRole, titleText);
        item->setData(Qt::UserRole + 1, urlText);
        item->setToolTip(urlText.isEmpty() ? display : urlText);
        saveTips();
    });

    connect(m_removeTipButton, &QPushButton::clicked, tab, [this, updateButtons]() {
        if (tipsFilePath().isEmpty())
            return;
        QListWidgetItem* item = m_tipsList->currentItem();
        if (!item)
            return;
        const QString name = item->text();
        if (QMessageBox::question(this, QStringLiteral("Удалить ссылку"),
                                  QStringLiteral("Удалить «%1»?").arg(name))
            != QMessageBox::Yes) {
            return;
        }
        delete item;
        saveTips();
        updateButtons();
    });

    connect(m_openTipButton, &QPushButton::clicked, tab, [openCurrent]() { openCurrent(); });

    updateButtons();
    return tab;
}

QWidget* MainWindow::buildSettingsTab()
{
    auto* tab = new QWidget;
    auto* layout = new QVBoxLayout(tab);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(12);

    auto* form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);

    m_tipsPathEdit = new QLineEdit(SettingsManager::instance().tipsPath());
    m_mdbPathEdit = new QLineEdit(SettingsManager::instance().mdbPath());
    m_devicesDbPathEdit = new QLineEdit(SettingsManager::instance().devicesDbPath());
    m_devicesDbPathEdit->setReadOnly(true);

    auto* tipsRow = new QWidget;
    auto* tipsLayout = new QHBoxLayout(tipsRow);
    tipsLayout->setContentsMargins(0, 0, 0, 0);
    auto* browseTips = new QPushButton(QStringLiteral("Обзор…"));
    browseTips->setObjectName(QStringLiteral("btnSecondary"));
    tipsLayout->addWidget(m_tipsPathEdit, 1);
    tipsLayout->addWidget(browseTips);
    connect(browseTips, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(
            this, QStringLiteral("Папка фишек"), m_tipsPathEdit->text());
        if (!dir.isEmpty())
            m_tipsPathEdit->setText(dir);
    });

    auto* mdbRow = new QWidget;
    auto* mdbLayout = new QHBoxLayout(mdbRow);
    mdbLayout->setContentsMargins(0, 0, 0, 0);
    auto* browseMdb = new QPushButton(QStringLiteral("Обзор…"));
    browseMdb->setObjectName(QStringLiteral("btnSecondary"));
    mdbLayout->addWidget(m_mdbPathEdit, 1);
    mdbLayout->addWidget(browseMdb);
    connect(browseMdb, &QPushButton::clicked, this, [this] {
        const QString file = QFileDialog::getOpenFileName(
            this, QStringLiteral("База приборов (MDB/ACCDB)"), m_mdbPathEdit->text(),
            QStringLiteral("Microsoft Access (*.mdb *.accdb);;Все файлы (*.*)"));
        if (!file.isEmpty())
            m_mdbPathEdit->setText(file);
    });

    form->addRow(QStringLiteral("Папка фишек:"), tipsRow);
    form->addRow(QStringLiteral("Файл приборов (MDB):"), mdbRow);
    form->addRow(QStringLiteral("Локальный кэш приборов:"), m_devicesDbPathEdit);

    m_settingsMdbStatusLabel = new QLabel;
    m_settingsMdbStatusLabel->setWordWrap(true);

    layout->addLayout(form);
    layout->addWidget(m_settingsMdbStatusLabel);
    layout->addWidget(makeHLine());

    auto* buttons = new QHBoxLayout;
    buttons->addStretch(1);
    auto* saveButton = new QPushButton(QStringLiteral("Сохранить"));
    buttons->addWidget(saveButton);
    layout->addLayout(buttons);

    connect(saveButton, &QPushButton::clicked, this, &MainWindow::saveSettings);
    layout->addStretch(1);
    return tab;
}

void MainWindow::saveSettings()
{
    SettingsManager& settings = SettingsManager::instance();
    const QString oldTipsPath = settings.tipsPath();

    settings.setTipsPath(m_tipsPathEdit->text().trimmed());
    settings.setMdbPath(m_mdbPathEdit->text().trimmed());

    if (m_devicesWidget)
        m_devicesWidget->onSettingsChanged();

    updateSettingsInfo();
    updateHeaderStatus();

    if (oldTipsPath != settings.tipsPath() || (m_tabs && m_tabs->currentWidget() == m_tipsTab))
        refreshTips();

    statusBar()->showMessage(QStringLiteral("Настройки сохранены."), 4000);
}

void MainWindow::onTabChanged(int index)
{
    if (!m_tabs)
        return;
    if (m_tabs->widget(index) == m_tipsTab)
        refreshTips();
}

QString MainWindow::tipsFilePath() const
{
    const QString dir = SettingsManager::instance().tipsPath();
    if (dir.isEmpty())
        return {};
    return QDir(dir).filePath(QStringLiteral("tips.json"));
}

void MainWindow::refreshTips()
{
    if (!m_tipsList)
        return;

    m_tipsList->clear();

    const QString path = tipsFilePath();
    const bool hasPath = !path.isEmpty();

    m_addTipButton->setEnabled(hasPath);
    m_editTipButton->setEnabled(false);
    m_removeTipButton->setEnabled(false);
    m_openTipButton->setEnabled(false);

    if (!hasPath) {
        auto* item = new QListWidgetItem(
            QStringLiteral("Папка фишек не выбрана. Укажите её в настройках."));
        item->setFlags(Qt::NoItemFlags);
        item->setForeground(Qt::gray);
        m_tipsList->addItem(item);
        return;
    }

    QFile file(path);
    QJsonArray arr;
    if (file.exists()) {
        if (file.open(QIODevice::ReadOnly)) {
            arr = QJsonDocument::fromJson(file.readAll()).array();
            file.close();
        } else {
            auto* item = new QListWidgetItem(
                QStringLiteral("Не удалось прочитать файл фишек: %1").arg(path));
            item->setFlags(Qt::NoItemFlags);
            item->setForeground(Qt::gray);
            m_tipsList->addItem(item);
            statusBar()->showMessage(QStringLiteral("Не удалось прочитать tips.json"), 5000);
            return;
        }
    }

    for (const QJsonValue& value : arr) {
        const QJsonObject obj = value.toObject();
        const QString titleText = obj.value(QStringLiteral("title")).toString().trimmed();
        const QString urlText = obj.value(QStringLiteral("url")).toString().trimmed();
        if (titleText.isEmpty() && urlText.isEmpty())
            continue;
        const QString display = titleText.isEmpty() ? urlText : titleText;
        auto* item = new QListWidgetItem(display, m_tipsList);
        item->setData(Qt::UserRole, titleText);
        item->setData(Qt::UserRole + 1, urlText);
        item->setToolTip(urlText.isEmpty() ? display : urlText);
    }

    if (m_tipsList->count() == 0) {
        auto* item = new QListWidgetItem(QStringLiteral("Пока нет фишек. Нажмите «Добавить ссылку»."));
        item->setFlags(Qt::NoItemFlags);
        item->setForeground(Qt::gray);
        m_tipsList->addItem(item);
    } else {
        m_tipsList->setCurrentRow(0);
    }

    const bool hasSelection = m_tipsList->currentItem() != nullptr
                              && (m_tipsList->currentItem()->flags() & Qt::ItemIsSelectable);
    m_editTipButton->setEnabled(hasSelection);
    m_removeTipButton->setEnabled(hasSelection);
    m_openTipButton->setEnabled(hasSelection);
}

void MainWindow::saveTips() const
{
    const QString path = tipsFilePath();
    if (path.isEmpty() || !m_tipsList)
        return;

    QDir().mkpath(QFileInfo(path).absolutePath());

    QJsonArray arr;
    for (int i = 0; i < m_tipsList->count(); ++i) {
        const QListWidgetItem* item = m_tipsList->item(i);
        if (!item || !(item->flags() & Qt::ItemIsSelectable))
            continue;
        QJsonObject obj;
        obj.insert(QStringLiteral("title"), item->data(Qt::UserRole).toString());
        obj.insert(QStringLiteral("url"), item->data(Qt::UserRole + 1).toString());
        arr.append(obj);
    }

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QMessageBox::warning(const_cast<MainWindow*>(this), QStringLiteral("Фишки"),
                             QStringLiteral("Не удалось сохранить файл:\n%1").arg(path));
        return;
    }
    file.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    file.close();
}

void MainWindow::updateSettingsInfo()
{
    if (m_tipsPathEdit)
        m_tipsPathEdit->setText(SettingsManager::instance().tipsPath());
    if (m_mdbPathEdit)
        m_mdbPathEdit->setText(SettingsManager::instance().mdbPath());
    if (m_devicesDbPathEdit)
        m_devicesDbPathEdit->setText(SettingsManager::instance().devicesDbPath());

    if (m_settingsMdbStatusLabel) {
        const QString mdbPath = SettingsManager::instance().mdbPath();
        if (mdbPath.trimmed().isEmpty()) {
            m_settingsMdbStatusLabel->setText(QStringLiteral("Файл MDB не выбран."));
        } else if (!QFileInfo::exists(mdbPath)) {
            m_settingsMdbStatusLabel->setText(
                QStringLiteral("Файл MDB не найден: %1").arg(mdbPath));
        } else {
            m_settingsMdbStatusLabel->setText(QStringLiteral(
                "Файл MDB доступен. Приборы читаются из локального кэша; "
                "для обновления используйте «Обновить из MDB» на вкладке «Приборы»."));
        }
    }
}

void MainWindow::updateHeaderStatus()
{
    if (!m_headerStatusLabel)
        return;
    const QString tipsPath = SettingsManager::instance().tipsPath();
    if (tipsPath.isEmpty())
        m_headerStatusLabel->setText(QStringLiteral("Папка фишек не выбрана"));
    else
        m_headerStatusLabel->setText(QStringLiteral("Фишки: %1").arg(QDir(tipsPath).dirName().isEmpty() ? tipsPath : QDir(tipsPath).dirName()));
}
