#pragma once

#include <QDialog>
#include <QList>
#include <QStringList>

#include "devicerepository.h"
#include "fgisclient.h"

class QLabel;
class QProgressBar;
class QPushButton;
class QTableWidget;

/// Отдельное окно ФГИС «Аршин»: приборы с истекающей/просроченной поверкой,
/// поиск по API и последовательное обновление поверок.
class FgisWindow : public QDialog {
    Q_OBJECT
public:
    explicit FgisWindow(QWidget* parent = nullptr);
    ~FgisWindow() override;

    void reload();

signals:
    void statusMessage(const QString& message);
    void devicesChanged();
    /// Запрос перечитать базу приборов из MDB (кнопка «Обновить из MDB»).
    void requestMdbImport();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void refreshTable(const QString& keepId = QString());
    void updateDetails();
    void updateSummary();

    const Device* selectedDevice() const;
    int rowForDeviceId(const QString& id) const;
    QString storedLatestOrg(const QString& deviceId);

    void openSearch();
    void openSelectedCard();
    void showSelectedDetails();

    void startBulkUpdate();
    void stopBulkUpdate();
    void sendNextRequest();
    void finishBulkUpdate(const QString& reason = QString());
    void handleSearchFinished(int requestId, const QList<FgisVriResult>& results,
                              int total, const QString& error);
    void applyResults(const Device& device, const QList<FgisVriResult>& results);

    DeviceRepository m_repo;
    FgisClient* m_client = nullptr;

    QList<Device> m_devices;
    QStringList m_queue;
    int m_queueIndex = 0;
    int m_requestId = 0;
    int m_activeRequestId = -1;
    bool m_running = false;
    bool m_stopRequested = false;
    int m_checkedCount = 0;
    int m_updatedCount = 0;
    int m_failedCount = 0;
    QString m_currentCheckedAt;

    QTableWidget* m_table = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QLabel* m_statusLabel = nullptr;
    QLabel* m_detailsLabel = nullptr;
    QProgressBar* m_progress = nullptr;
    QPushButton* m_searchButton = nullptr;
    QPushButton* m_updateButton = nullptr;
    QPushButton* m_mdbButton = nullptr;
    QPushButton* m_cardButton = nullptr;
    QPushButton* m_detailsButton = nullptr;
};
