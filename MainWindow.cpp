//
// QtRadioConfig — MainWindow.cpp
// Author : Sylvain Deguire (VA2OPS)
//
#include "MainWindow.h"
#include "RigTools.h"
#include <QFileInfo>
#include "RadioEditor.h"
#include "Theme.h"
#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListView>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>

// A drop-down the mouse wheel does NOT change. Turning the wheel to scroll the
// window while the pointer happened to be over a list changed that list - on
// the USB device list, that silently picked ANOTHER radio's device (12-29).
// The wheel is passed on, so it scrolls the window as expected.
class QuietCombo : public QComboBox {
public:
    using QComboBox::QComboBox;
protected:
    void wheelEvent(QWheelEvent *e) override { e->ignore(); }
};

static QComboBox *fullCombo()
{
    // A drop-down that shows ALL its lines when opened.
    auto *c = new QuietCombo;
    c->setMaxVisibleItems(40);
    c->setStyleSheet(QStringLiteral("QComboBox { combobox-popup: 0; }"));
    c->setMinimumContentsLength(16);
    return c;
}

// The closed box reads "Select" until the operator picks something. "Select"
// is the first entry, current at the start, and its line is hidden in the
// opened list - so nothing is ever chosen for the operator, and the list
// holds the real choices only.
static void fillSelect(QComboBox *c, const QList<QPair<QString, QString>> &items, const QString &keepData)
{
    c->blockSignals(true);
    c->clear();
    c->addItem(QStringLiteral("Select"), QString());
    for (const auto &it : items) c->addItem(it.first, it.second);
    if (auto *lv = qobject_cast<QListView *>(c->view())) lv->setRowHidden(0, true);
    const int idx = keepData.isEmpty() ? 0 : c->findData(keepData);
    c->setCurrentIndex(idx > 0 ? idx : 0);
    c->blockSignals(false);
}

MainWindow::MainWindow(const QString &systemDir, const QString &userDir, QWidget *parent)
    : QWidget(parent), m_store(systemDir, userDir)
{
    setWindowTitle(QStringLiteral("LiaisonOS Radio Configuration"));

    // ---- messages: on screen, with their reason, until closed -----------------
    m_noticeBox = new QFrame;
    m_noticeText = new QLabel; m_noticeText->setWordWrap(true);
    m_noticeText->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *close = new QPushButton(QStringLiteral("✕"));
    close->setObjectName(QStringLiteral("flat")); close->setFixedWidth(34);
    connect(close, &QPushButton::clicked, m_noticeBox, &QWidget::hide);
    auto *nl = new QHBoxLayout(m_noticeBox);
    nl->addWidget(m_noticeText, 1); nl->addWidget(close, 0, Qt::AlignTop);
    m_noticeBox->hide();

    // ---- add a radio: two drop-downs --------------------------------------------
    m_brand = fullCombo();
    m_model = fullCombo();
    m_model->setMinimumContentsLength(28);
    m_model->setEnabled(false);                         // until a brand is selected
    m_open = new QPushButton(QStringLiteral("Open"));
    m_open->setEnabled(false);
    connect(m_brand, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { onBrandChanged(); });
    connect(m_model, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] {
        m_open->setEnabled(m_model->currentIndex() > 0); });
    connect(m_open, &QPushButton::clicked, this, &MainWindow::onOpenCatalog);
    auto *addBox = new QGroupBox(QStringLiteral("Add a radio"));
    auto *addLay = new QHBoxLayout(addBox);
    addLay->addWidget(new QLabel(QStringLiteral("Brand:"))); addLay->addWidget(m_brand);
    addLay->addWidget(new QLabel(QStringLiteral("Model:"))); addLay->addWidget(m_model, 1);
    addLay->addWidget(m_open);

    // ---- my radios ----------------------------------------------------------------
    m_table = new QTableWidget(0, 4);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Radio"), QStringLiteral("State"),
                                        QStringLiteral("Enabled"), QString()});
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_table->verticalHeader()->hide();
    m_table->setSelectionMode(QAbstractItemView::NoSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setFocusPolicy(Qt::NoFocus);
    m_table->setShowGrid(false);
    auto *mineBox = new QGroupBox(QStringLiteral("My radios"));
    auto *mineLay = new QVBoxLayout(mineBox);
    mineLay->addWidget(m_table);

    auto *root = new QVBoxLayout(this);
    root->addWidget(m_noticeBox);
    root->addWidget(addBox);
    root->addWidget(mineBox, 1);
    resize(860, 560);

    connect(&m_probe, &DeviceProbe::changed, this, &MainWindow::onDevicesChanged);
    connect(&m_bind, &RigBind::finished, this, &MainWindow::onBindFinished);

    // The truth from the first screen: a radio whose device is not here is
    // already off when the list is drawn.
    const QStringList off = m_store.reconcile(m_probe.presence());
    if (!off.isEmpty()) {
        notice(QStringLiteral("Switched off, because its own device was not found on this computer (USB not "
                              "plugged in, or Bluetooth not paired): %1. Switch it back on once it is.").arg(off.join(", ")));
        m_bind.apply();
    }
    refresh(true);
}

QString MainWindow::standing() const
{
    QStringList parts;
    if (!m_damaged.isEmpty())
        parts << QStringLiteral("These radio files of yours cannot be read, so their radios are NOT in the list "
                                "(folder ~/.config/liaisonos/radios.d). Repair or remove the file:\n  ")
                 + m_damaged.join(QStringLiteral("\n  "));
    if (!m_bindProblem.isEmpty()) parts << m_bindProblem;
    return parts.join(QStringLiteral("\n\n"));
}

void MainWindow::clearNotice()
{
    const QString still = standing();
    if (still.isEmpty()) { m_noticeBox->hide(); return; }
    notice(QString());
}

bool MainWindow::modeRunsOn(const QString &file, const QString &what)
{
    // A mode's rig daemon holds this radio's own CAT name (/dev/cat-<id>).
    // Taking the radio away under it leaves the mode running on a device that
    // no longer has a name. (Bluetooth and no-CAT radios have no such daemon.)
    if (file.endsWith(QLatin1String(".bt.json"))) return false;
    const QString dev = QStringLiteral("/dev/cat-") + QFileInfo(file).completeBaseName();
    const qint64 pid = RigTools::rigDaemonOn(dev);
    if (!pid) return false;
    Radio r; m_store.find(file, &r);
    notice(QStringLiteral("%1 was NOT %2: a mode is running on it right now (rig daemon, process %3). "
                          "Stop that mode first. Nothing was changed.").arg(r.name().isEmpty() ? file : r.name(), what).arg(pid));
    return true;
}

void MainWindow::notice(const QString &textIn, bool problemIn)
{
    // A standing problem (a radio file that cannot be read, a binding that
    // failed) stays under whatever is said next: one notice never erases another.
    const QString still = standing();
    const QString text = textIn.isEmpty() ? still : (still.isEmpty() ? textIn : textIn + QStringLiteral("\n\n") + still);
    const bool problem = problemIn || !still.isEmpty();
    m_noticeBox->setStyleSheet(problem
        ? QStringLiteral("QFrame{background:#3a1414;border:1px solid #cc4444;border-radius:6px;}QLabel{color:#ffd7d7;border:none;}")
        : QStringLiteral("QFrame{background:#16301a;border:1px solid #3f8f4f;border-radius:6px;}QLabel{color:#d7ffd9;border:none;}"));
    m_noticeText->setText(text);
    m_noticeBox->show();
}

void MainWindow::fillCatalog()
{
    const QString brand = m_brand->currentData().toString();   // "" while it reads "Select"
    const QString model = m_model->currentData().toString();
    m_catalog.clear();
    for (const Radio &r : m_store.factoryModels())
        m_catalog[r.data.value("vendor").toString().trimmed()].append(r);
    QStringList brands = m_catalog.keys();
    std::sort(brands.begin(), brands.end(), [](const QString &a, const QString &b) { return a.toLower() < b.toLower(); });
    QList<QPair<QString, QString>> items;
    for (const QString &b : brands) items.append({b, b});
    fillSelect(m_brand, items, brand);
    onBrandChanged();
    // what the operator had selected in Model stays selected across a refresh
    if (!model.isEmpty()) {
        const int i = m_model->findData(model);
        if (i > 0) m_model->setCurrentIndex(i);
    }
}

void MainWindow::onBrandChanged()
{
    const QString brand = m_brand->currentData().toString();
    QList<QPair<QString, QString>> items;
    for (const Radio &r : m_catalog.value(brand))
        items.append({r.data.value("model").toString(), r.file});
    fillSelect(m_model, brand.isEmpty() ? QList<QPair<QString, QString>>() : items, QString());
    m_model->setEnabled(!brand.isEmpty());              // disabled until a brand is selected
    m_open->setEnabled(false);
}

void MainWindow::onOpenCatalog()
{
    if (m_model->currentIndex() <= 0) return;
    // A NEW radio made from the factory model: it gets its own name and file
    // ("… 2" if you already have one of that model). The model itself stays.
    for (Radio r : m_catalog.value(m_brand->currentData().toString()))
        if (r.file == m_model->currentData().toString()) {
            r.file.clear(); r.saved = false;
            r.data.remove("usb"); r.data.remove("audio_usb"); r.data.remove("enabled");
            openEditorFor(r, false);
            return;
        }
}

void MainWindow::refresh(bool resort)
{
    const Presence &p = m_probe.presence();
    QMap<QString, Radio> mine;
    for (const Radio &r : m_store.load()) if (r.saved) mine.insert(r.file, r);
    // A radio file that cannot be read is said, not skipped in silence.
    const QStringList bad = m_store.damaged();
    if (bad != m_damaged) {
        m_damaged = bad;
        if (!m_damaged.isEmpty()) notice(QString());
        else if (m_noticeBox->isVisible() && m_noticeText->text().contains(QStringLiteral("cannot be read, so their radios"))) clearNotice();
    }

    // Rows keep their place while devices come and go: a row never moves under
    // a finger. The order is only redone after something the operator did.
    QStringList order;
    for (const QString &f : m_order) if (mine.contains(f)) order << f;
    for (const QString &f : mine.keys()) if (!order.contains(f)) order << f;
    if (resort)
        std::stable_sort(order.begin(), order.end(), [&](const QString &a, const QString &b) {
            const bool ea = RadioStore::isEnabled(mine[a].data), eb = RadioStore::isEnabled(mine[b].data);
            if (ea != eb) return ea;
            return mine[a].name().toLower() < mine[b].name().toLower(); });
    m_order = order;

    m_table->setRowCount(order.size());
    for (int row = 0; row < order.size(); ++row) {
        const Radio &r = mine[order[row]];
        const QString file = r.file;
        const bool on = RadioStore::isEnabled(r.data);

        auto *name = new QLabel(r.name());
        name->setStyleSheet(QStringLiteral("font-weight:bold;padding:6px;%1").arg(on ? QString() : QStringLiteral("color:#8a8a8a;")));
        m_table->setCellWidget(row, 0, name);

        // The words matter. A USB device that is plugged in is "Connected".
        // A Bluetooth radio known to this computer is "Paired" - that is NOT
        // connected; "connected now" is only added when a live link is there.
        QString why, state, colour;
        const bool isBt = r.data.contains("bluetooth");
        const QString mac = r.data.value("bluetooth").toObject().value("mac").toString().trimmed().toLower();
        if (!RadioStore::hasDevice(r.data)) {
            state = isBt ? QStringLiteral("Not bound — pick its Bluetooth device")
                         : QStringLiteral("Not bound — pick its device");
            colour = QStringLiteral("#e0a030");
        } else if (isBt) {
            if (!p.btKnown) {
                state = QStringLiteral("Bluetooth pairings could not be read"); colour = QStringLiteral("#e0a030");
            } else if (p.btPaired.contains(mac)) {
                state = p.btConnected.contains(mac) ? QStringLiteral("Paired — connected now") : QStringLiteral("Paired");
                colour = rcTheme::accent();
            } else {
                state = QStringLiteral("Not paired"); colour = QStringLiteral("#9a9a9a");
            }
        } else if (RadioStore::devicePresent(r.data, p, &why)) {
            state = QStringLiteral("Connected"); colour = rcTheme::accent();
        } else {
            state = QStringLiteral("Not connected — ") + why; colour = QStringLiteral("#9a9a9a");
        }
        auto *st = new QLabel(state);
        st->setStyleSheet(QStringLiteral("color:%1;padding:6px;").arg(colour));
        m_table->setCellWidget(row, 1, st);

        auto *sw = new QCheckBox;
        sw->setChecked(on);
        sw->setToolTip(QStringLiteral("Enabled: offered to the modes. Only possible when its device is connected."));
        connect(sw, &QCheckBox::clicked, this, [this, file](bool checked) { toggleEnabled(file, checked); });
        auto *cell = new QWidget; auto *cl = new QHBoxLayout(cell);
        cl->setContentsMargins(10, 0, 10, 0); cl->addWidget(sw, 0, Qt::AlignCenter);
        m_table->setCellWidget(row, 2, cell);

        // A pencil, not a word.
        auto *edit = new QPushButton;
        edit->setObjectName(QStringLiteral("pencil"));
        const QIcon pencil = QIcon::fromTheme(QStringLiteral("document-edit"));
        if (pencil.isNull()) edit->setText(QStringLiteral("\u270E"));
        else { edit->setIcon(pencil); edit->setIconSize(QSize(16, 16)); }
        edit->setToolTip(QStringLiteral("Edit %1").arg(r.name()));
        edit->setAccessibleName(QStringLiteral("Edit %1").arg(r.name()));
        edit->setFixedSize(34, 26);                        // small, and never touching the next row's
        connect(edit, &QPushButton::clicked, this, [this, file] { openEditor(file, false); });
        auto *editCell = new QWidget; auto *el = new QHBoxLayout(editCell);
        el->setContentsMargins(8, 5, 8, 5); el->addWidget(edit, 0, Qt::AlignCenter);
        m_table->setCellWidget(row, 3, editCell);
    }
    m_table->resizeRowsToContents();
    fillCatalog();
}

void MainWindow::onDevicesChanged()
{
    // Something was plugged, unplugged or paired - this very moment.
    // ...unless it is our own re-binding making the USB names blink: then the
    // list is redrawn, but no radio is switched off until that has settled
    // (onBindFinished looks again).
    if (m_bind.busy()) { refresh(false); if (m_editor) m_editor->devicesChanged(); return; }
    const QStringList off = m_store.reconcile(m_probe.presence());
    if (!off.isEmpty()) {
        notice(QStringLiteral("Switched off, because its own device is no longer there (USB unplugged, or "
                              "Bluetooth no longer paired): %1. Its binding is kept. Switch it back on once it is back.").arg(off.join(", ")));
        m_bind.apply();
    }
    refresh(false);
    if (m_editor) m_editor->devicesChanged();
}

void MainWindow::toggleEnabled(const QString &file, bool on)
{
    if (!on && modeRunsOn(file, QStringLiteral("switched off"))) { refresh(false); return; }
    const Outcome o = m_store.setEnabled(file, on, m_probe.presence());
    if (!o.ok) {
        notice(o.message);
        refresh(false);                                    // puts the switch back
        if (o.rebind) openEditor(file, true);              // straight to the form, device list highlighted
        return;
    }
    if (!o.warnings.isEmpty())
        notice(o.warnings.join(QStringLiteral("\n")));
    else if (!o.disabledOthers.isEmpty())
        notice(QStringLiteral("%1 was switched off: it shares the interface just enabled. Its settings are kept.")
                   .arg(o.disabledOthers.join(", ")), false);
    else
        clearNotice();
    m_bind.apply();
    refresh(true);
}

void MainWindow::openEditor(const QString &file, bool highlightDevice)
{
    Radio r;
    if (!m_store.find(file, &r)) { notice(QStringLiteral("This radio's file could not be read: %1").arg(file)); return; }
    openEditorFor(r, highlightDevice);
}

void MainWindow::openEditorFor(const Radio &r, bool highlightDevice)
{
    m_probe.refreshBluetooth();                        // a radio paired a moment ago must be in the list
    RadioEditor dlg(&m_store, &m_probe, r, highlightDevice, this);
    m_editor = &dlg;
    const bool done = dlg.exec() == QDialog::Accepted;
    m_editor = nullptr;
    if (!done) { refresh(false); return; }
    const Outcome o = dlg.result();
    if (dlg.removed())
        notice(QStringLiteral("%1 was removed. No other radio was changed.").arg(r.name()), false);
    else if (!o.warnings.isEmpty())
        notice(QStringLiteral("Saved, but:\n") + o.warnings.join(QStringLiteral("\n"))
               + (o.disabledOthers.isEmpty() ? QString()
                  : QStringLiteral("\n%1 was switched off: it shares this radio's interface.").arg(o.disabledOthers.join(", "))));
    else if (!o.disabledOthers.isEmpty())
        notice(QStringLiteral("Saved. %1 was switched off: it shares this radio's interface. Its settings are kept.")
                   .arg(o.disabledOthers.join(", ")), false);
    else
        clearNotice();
    m_bind.apply();
    refresh(true);
}

void MainWindow::onBindFinished(bool ok, const QString &message)
{
    // A binding failure is added UNDER what the notice already says (the names
    // of the radios just switched off), and stays until a binding succeeds.
    if (!ok) {
        const QString still = standing();                  // what stood there BEFORE this failure
        m_bindProblem = message;
        const QString cur = m_noticeBox->isVisible() ? m_noticeText->text() : QString();
        QString own = cur;
        if (!still.isEmpty() && own.endsWith(still)) own.chop(still.size());
        own = own.trimmed();
        if (own == message) own.clear();
        notice(own);
    } else if (!m_bindProblem.isEmpty()) {
        const QString was = m_bindProblem; m_bindProblem.clear();
        if (m_noticeBox->isVisible() && m_noticeText->text().trimmed() == was.trimmed()) clearNotice();
    }
    if (!m_bind.busy()) onDevicesChanged();            // the names have settled: now look
}
