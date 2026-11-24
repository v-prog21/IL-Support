#pragma once

#include <QDialog>
#include <QList>

#include "fgisclient.h"

class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;

/// Окно атрибутивного поиска в ФГИС «Аршин» (eapi/vri).
class FgisSearchDialog : public QDialog {
    Q_OBJECT
public:
    explicit FgisSearchDialog(QWidget* parent = nullptr);

    /// Заполняет поля данными выбранного прибора.
    void prefill(const QString& miNumber, const QString& mitNumber,
                 const QString& docnum = QString());

private:
    void startSearch();
    void onSearchFinished(int requestId, const QList<FgisVriResult>& results,
                          int total, const QString& error);
    void openSelected();
    void populate(const QList<FgisVriResult>& results);
    void selectRecommendedRow();

    FgisClient* m_client = nullptr;

    QLineEdit* m_miNumber = nullptr;
    QLineEdit* m_mitNumber = nullptr;
    QLineEdit* m_docnum = nullptr;
    QLineEdit* m_orgTitle = nullptr;
    QLineEdit* m_dateFrom = nullptr;
    QLineEdit* m_dateTo = nullptr;
    QSpinBox* m_rows = nullptr;
    QPushButton* m_searchButton = nullptr;
    QPushButton* m_openButton = nullptr;
    QTableWidget* m_table = nullptr;
    QLabel* m_statusLabel = nullptr;

    QList<FgisVriResult> m_results;
    int m_requestId = 0;
    bool m_loading = false;
};
