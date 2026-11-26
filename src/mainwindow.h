#pragma once

#include <QMainWindow>

class DevicesWidget;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTabWidget;
class QWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);

private slots:
    void saveSettings();
    void onTabChanged(int index);

private:
    QWidget* buildHeaderBar();
    QWidget* buildTipsTab();
    QWidget* buildSettingsTab();

    void refreshTips();
    void saveTips() const;
    QString tipsFilePath() const;
    void updateSettingsInfo();
    void updateHeaderStatus();

    QTabWidget* m_tabs = nullptr;
    QWidget* m_tipsTab = nullptr;
    DevicesWidget* m_devicesWidget = nullptr;
    QWidget* m_settingsTab = nullptr;

    // Header
    QLabel* m_headerStatusLabel = nullptr;

    // Tips
    QListWidget* m_tipsList = nullptr;
    QPushButton* m_addTipButton = nullptr;
    QPushButton* m_editTipButton = nullptr;
    QPushButton* m_removeTipButton = nullptr;
    QPushButton* m_openTipButton = nullptr;

    // Settings
    QLineEdit* m_tipsPathEdit = nullptr;
    QLineEdit* m_mdbPathEdit = nullptr;
    QLineEdit* m_devicesDbPathEdit = nullptr;
    QLabel* m_settingsMdbStatusLabel = nullptr;
};
