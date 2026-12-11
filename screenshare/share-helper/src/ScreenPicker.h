#pragma once

#include <QDialog>
#include <QModelIndex>

class QAbstractListModel;
class QListView;
class QTabWidget;

// Lets the user pick a screen or a window for getDisplayMedia().
// The models come from QWebEngineDesktopMediaRequest (Qt 6.7+).
class ScreenPicker : public QDialog {
    Q_OBJECT
public:
    enum class Kind { Screen, Window };

    ScreenPicker(QAbstractListModel *screens, QAbstractListModel *windows, QWidget *parent = nullptr);

    Kind kind() const;
    QModelIndex index() const;

private:
    QTabWidget *m_tabs;
    QListView *m_screens;
    QListView *m_windows;
};
