#include "ScreenPicker.h"

#include <QAbstractListModel>
#include <QDialogButtonBox>
#include <QListView>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

ScreenPicker::ScreenPicker(QAbstractListModel *screens, QAbstractListModel *windows, QWidget *parent)
    : QDialog(parent), m_tabs(new QTabWidget(this)), m_screens(new QListView(this)), m_windows(new QListView(this)) {
    setWindowTitle(tr("Choose what to share"));
    resize(460, 360);

    m_screens->setModel(screens);
    m_windows->setModel(windows);
    m_tabs->addTab(m_screens, tr("Entire screen"));
    m_tabs->addTab(m_windows, tr("Window"));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Share"));
    buttons->button(QDialogButtonBox::Ok)->setEnabled(false);

    auto updateOk = [this, buttons] { buttons->button(QDialogButtonBox::Ok)->setEnabled(index().isValid()); };
    connect(m_screens->selectionModel(), &QItemSelectionModel::currentChanged, this, updateOk);
    connect(m_windows->selectionModel(), &QItemSelectionModel::currentChanged, this, updateOk);
    connect(m_tabs, &QTabWidget::currentChanged, this, updateOk);
    connect(m_screens, &QListView::doubleClicked, this, &QDialog::accept);
    connect(m_windows, &QListView::doubleClicked, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    // Preselect the first screen so one click on "Share" works.
    if (screens && screens->rowCount() > 0)
        m_screens->setCurrentIndex(screens->index(0, 0));

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_tabs);
    layout->addWidget(buttons);
}

ScreenPicker::Kind ScreenPicker::kind() const {
    return m_tabs->currentWidget() == m_windows ? Kind::Window : Kind::Screen;
}

QModelIndex ScreenPicker::index() const {
    return kind() == Kind::Window ? m_windows->currentIndex() : m_screens->currentIndex();
}
