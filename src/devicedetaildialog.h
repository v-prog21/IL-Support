#pragma once

#include <QDialog>
#include <QList>

#include "devicerepository.h"

class QFrame;
class QGridLayout;
class QLabel;
class QResizeEvent;
class QShowEvent;
class QTableWidget;

class DeviceDetailDialog : public QDialog {
    Q_OBJECT
public:
    DeviceDetailDialog(const Device& device, const QList<DeviceTest>& tests,
                       QWidget* parent = nullptr);

signals:
    void fgisRequested(const QString& vriId, const QString& numDoc);

private:
    struct InfoField {
        int row = 0;
        QLabel* field = nullptr;
        QLabel* value = nullptr;
    };

    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

    void scheduleInfoRowUpdate();
    void updateInfoRowHeights();
    int selectedTestIndex() const;

    QList<DeviceTest> m_tests;
    QTableWidget* m_testsTable = nullptr;
    QList<InfoField> m_infoFields;
    QFrame* m_infoCard = nullptr;
    QGridLayout* m_infoGrid = nullptr;
    bool m_updatingInfoRows = false;
};
