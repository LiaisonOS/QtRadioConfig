//
// QtRadioConfig — RadioEditor.cpp
// Author : Sylvain Deguire (VA2OPS)
//
#include "RadioEditor.h"
#include "DeviceProbe.h"
#include "Theme.h"
#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QStyle>
#include <QLineEdit>
#include <QListWidget>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QWheelEvent>

// A drop-down that shows ALL its lines when opened - no scrolling for a short list.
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
class QuietSpin : public QSpinBox {
public:
    using QSpinBox::QSpinBox;
protected:
    void wheelEvent(QWheelEvent *e) override { e->ignore(); }
};

static QComboBox *fullCombo(int minChars = 18)
{
    auto *c = new QuietCombo;
    c->setMaxVisibleItems(40);
    c->setStyleSheet(QStringLiteral("QComboBox { combobox-popup: 0; }"));
    c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    c->setMinimumContentsLength(minChars);
    return c;
}

static QComboBox *choice(std::initializer_list<QPair<QString, QString>> items, const QString &current)
{
    auto *c = fullCombo(14);
    for (const auto &it : items) c->addItem(it.first, it.second);
    // A value the radio's file holds but this list does not offer (a factory
    // Bluetooth channel 27, a hand-set baud rate) is KEPT: it gets its own
    // line and is selected. Opening and saving a radio never changes it.
    int idx = c->findData(current);
    if (idx < 0 && !current.isEmpty()) { c->addItem(current, current); idx = c->count() - 1; }
    c->setCurrentIndex(qMax(0, idx));
    return c;
}

static QLabel *hint(const QString &text = QString())
{
    auto *l = new QLabel(text);
    l->setWordWrap(true);
    l->setStyleSheet(QStringLiteral("color:#b8b8b8;font-size:12px;border:none;"));
    return l;
}

static QSpinBox *percent(int value)
{
    auto *s = new QuietSpin;
    s->setRange(-1, 100);
    s->setSpecialValueText(QStringLiteral("leave as it is"));   // shown at -1
    s->setSuffix(QStringLiteral(" %"));
    s->setValue(value);
    return s;
}

// A section the radio may or may not have (CAT, audio levels, VARA FM,
// Bluetooth): its title carries a tick box. Unticked, the section's fields are
// HIDDEN - only the title line stays, to tick it back.
static QVBoxLayout *sectionBody(QGroupBox *box)
{
    auto *body = new QWidget;
    auto *col = new QVBoxLayout(body);
    col->setContentsMargins(0, 0, 0, 0);
    col->setSpacing(8);
    auto *lay = new QVBoxLayout(box);
    lay->addWidget(body);
    body->setVisible(box->isChecked());
    QObject::connect(box, &QGroupBox::toggled, body, &QWidget::setVisible);
    return col;
}

// One field: its label ABOVE it, and no wider than what it holds. A number
// gets a narrow box; several fields share one line.
static QWidget *cell(const QString &label, QWidget *field, int width = 0)
{
    auto *w = new QWidget;
    auto *l = new QVBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0); l->setSpacing(2);
    auto *cap = new QLabel(label);
    cap->setStyleSheet(QStringLiteral("color:#b8b8b8;font-size:12px;border:none;"));
    l->addWidget(cap);
    l->addWidget(field);
    if (width > 0) { field->setFixedWidth(width); w->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred); }
    return w;
}

static QWidget *cell(const QString &label, QLayout *fields)
{
    auto *holder = new QWidget; fields->setContentsMargins(0, 0, 0, 0); holder->setLayout(fields);
    return cell(label, holder);
}

static QHBoxLayout *line(std::initializer_list<QWidget *> cells, bool fill = false)
{
    auto *h = new QHBoxLayout;
    h->setSpacing(14);
    // (no alignment flag: with one, a field would shrink to its hint instead of filling its share of the line)
    for (QWidget *c : cells) h->addWidget(c, c->sizePolicy().horizontalPolicy() == QSizePolicy::Fixed ? 0 : 1);
    if (!fill) h->addStretch(1);
    return h;
}

static QStringList linesOf(const QJsonValue &v)
{
    QStringList l;
    for (const QJsonValue &x : v.toArray()) l << x.toString();
    return l;
}

RadioEditor::RadioEditor(RadioStore *store, DeviceProbe *probe, const Radio &radio,
                         bool highlightDevice, QWidget *parent)
    : QDialog(parent), m_store(store), m_probe(probe), m_radio(radio)
{
    m_tools = new RigTools(this);
    setWindowTitle(QStringLiteral("LiaisonOS Radio Configuration"));
    setModal(true);
    const QJsonObject &d = m_radio.data;

    // ---- which radio this is: said first, in large letters -------------------
    auto *heading = new QLabel(QStringLiteral("%1 — <span style=\"color:%2;\">%3</span>")
        .arg(m_radio.saved ? QStringLiteral("Edit Radio") : QStringLiteral("Add this radio"),
             rcTheme::accent(), m_radio.name().toHtmlEscaped()));
    heading->setTextFormat(Qt::RichText);
    heading->setStyleSheet(QStringLiteral("font-size:20px;font-weight:bold;padding:2px 0 6px 0;"));

    // ---- Radio ---------------------------------------------------------------
    m_vendor = new QLineEdit(d.value("vendor").toString());
    m_model  = new QLineEdit(d.value("model").toString());
    m_vendor->setPlaceholderText(QStringLiteral("Brand, e.g. Yaesu"));
    m_model->setPlaceholderText(QStringLiteral("Model, e.g. FT-897D (DigiRig)"));
    const QStringList bands = linesOf(d.value("bands"));
    m_hf = new QCheckBox("HF"); m_vhf = new QCheckBox("VHF"); m_uhf = new QCheckBox("UHF");
    m_hf->setChecked(bands.contains("HF")); m_vhf->setChecked(bands.contains("VHF")); m_uhf->setChecked(bands.contains("UHF"));
    auto *bandRow = new QHBoxLayout;
    bandRow->addWidget(m_hf); bandRow->addWidget(m_vhf); bandRow->addWidget(m_uhf); bandRow->addStretch(1);
    m_enabled = new QCheckBox(QStringLiteral("Radio enabled"));
    m_enabled->setChecked(m_radio.saved && RadioStore::isEnabled(d) && RadioStore::hasDevice(d));
    m_enabled->setToolTip(QStringLiteral("An enabled radio is offered to the modes. A radio can only be "
                                         "enabled when its own device is picked and is here."));
    auto *idBox = new QGroupBox(QStringLiteral("Radio"));
    auto *idCol = new QVBoxLayout(idBox);
    idCol->setSpacing(8);
    idCol->addLayout(line({cell(QStringLiteral("Brand"), m_vendor), cell(QStringLiteral("Model"), m_model)}, true));
    auto *bandsEnabled = new QHBoxLayout;
    bandsEnabled->addWidget(cell(QStringLiteral("Bands this radio may be used on"), bandRow));
    bandsEnabled->addSpacing(24);
    bandsEnabled->addWidget(m_enabled, 0, Qt::AlignBottom);
    bandsEnabled->addStretch(1);
    idCol->addLayout(bandsEnabled);
    idCol->addWidget(hint(QStringLiteral("A mode that needs a band you did not tick refuses to start on this radio.")));

    // ---- its interface -------------------------------------------------------
    m_usb = fullCombo(46);
    m_usbNote = hint();
    m_usbBox = new QFrame;
    auto *usbLay = new QVBoxLayout(m_usbBox);
    usbLay->setContentsMargins(6, 6, 6, 6);
    usbLay->addWidget(m_usb);
    usbLay->addWidget(m_usbNote);
    if (highlightDevice)
        m_usbBox->setStyleSheet(QStringLiteral("QFrame{border:2px solid #ffa500;border-radius:6px;}"));

    m_sound = fullCombo(46);
    m_soundNote = hint();
    m_kiss = new QCheckBox(QStringLiteral("This radio has its own KISS TNC on its USB port (TH-D72…)"));
    m_kiss->setChecked(d.contains("kiss_usb"));
    m_kissBaud = fullCombo(8);
    for (const char *b : {"1200", "2400", "4800", "9600", "19200", "38400", "57600", "115200"}) m_kissBaud->addItem(b, QString(b));
    {
        const QString kb = QString::number(d.value("kiss_usb").toObject().value("baud").toInt(9600));
        if (m_kissBaud->findData(kb) < 0) m_kissBaud->addItem(kb, kb);          // an unusual stored rate is kept
        m_kissBaud->setCurrentIndex(m_kissBaud->findData(kb));
    }
    auto *kissRow = new QHBoxLayout;
    m_kissBaud->setFixedWidth(110);
    kissRow->addWidget(m_kiss); kissRow->addSpacing(12); kissRow->addWidget(new QLabel(QStringLiteral("Baud:"))); kissRow->addWidget(m_kissBaud); kissRow->addStretch(1);
    connect(m_kiss, &QCheckBox::toggled, m_kissBaud, &QWidget::setEnabled);
    m_kissBaud->setEnabled(m_kiss->isChecked());

    auto *ifBox = new QGroupBox(QStringLiteral("Interface of this radio"));
    auto *ifLay = new QVBoxLayout(ifBox);
    ifLay->addWidget(new QLabel(QStringLiteral("USB device (CAT / PTT adapter, DigiRig…):")));
    ifLay->addWidget(m_usbBox);
    ifLay->addWidget(new QLabel(QStringLiteral("Sound interface — only for a radio with NO CAT cable (DigiRig Lite, SignaLink, VOX):")));
    ifLay->addWidget(m_sound);
    ifLay->addWidget(m_soundNote);
    ifLay->addLayout(kissRow);
    ifLay->addWidget(hint(QStringLiteral("KISS over USB: no CAT and no sound card - Mesh25 and YAAC talk KISS straight to the radio.")));

    // ---- CAT -------------------------------------------------------------------
    const QJsonObject rc = d.value("rigctrl").toObject();
    m_catBox = new QGroupBox(QStringLiteral("CAT control (Hamlib)"));
    m_catBox->setCheckable(true);
    m_catBox->setChecked(d.contains("rigctrl"));
    m_rigId = new QLineEdit(rc.value("id").toString());
    m_rigId->setPlaceholderText(QStringLiteral("Hamlib rig number, e.g. 1043"));
    m_baud = choice({{"radio default", ""}, {"4800", "4800"}, {"9600", "9600"}, {"19200", "19200"},
                     {"38400", "38400"}, {"57600", "57600"}, {"115200", "115200"}}, rc.value("baud").toString());
    m_ptt = choice({{"RIG", "RIG"}, {"RTS", "RTS"}, {"DTR", "DTR"}, {"NONE", "NONE"}}, rc.value("ptt").toString("RIG"));
    m_rigConf = new QLineEdit(rc.value("conf").toString());
    m_rigConf->setPlaceholderText(QStringLiteral("Extra Hamlib settings, e.g. serial_handshake=None (optional)"));
    m_pttOnly = new QCheckBox(QStringLiteral("PTT only (no frequency or mode control)"));
    {   // ticked for true / "true" only: a file that says "false" used to open ticked, and Save then wrote "true"
        const QJsonValue po = rc.value("pttOnly");
        m_pttOnly->setChecked(po.isBool() ? po.toBool() : po.toString().trimmed().toLower() == QLatin1String("true"));
    }
    m_primeRig = new QCheckBox(QStringLiteral("Prime the radio before use"));
    m_primeRig->setChecked(rc.value("primeRig").toBool());
    // ---- the tests: on THIS radio's own device ---------------------------------
    m_find = new QPushButton(QStringLiteral("Find…"));
    m_find->setObjectName(QStringLiteral("secondary"));
    m_find->setToolTip(QStringLiteral("Look the radio up in Hamlib's list and fill in its rig ID."));
    auto *idRow = new QHBoxLayout; idRow->addWidget(m_rigId, 1); idRow->addWidget(m_find);
    m_testCat = new QPushButton(QStringLiteral("Test CAT"));
    m_testCat->setObjectName(QStringLiteral("secondary"));
    m_testPtt = new QPushButton(QStringLiteral("Test PTT"));
    m_testPtt->setObjectName(QStringLiteral("secondary"));
    m_diag = new QPushButton(QStringLiteral("Diagnostic report"));
    m_diag->setObjectName(QStringLiteral("secondary"));
    auto *testRow = new QHBoxLayout;
    testRow->addWidget(m_testCat); testRow->addWidget(m_testPtt); testRow->addWidget(m_diag); testRow->addStretch(1);
    m_catResult = new QLabel; m_catResult->setWordWrap(true); m_catResult->setVisible(false);
    m_catResult->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto *catCol = sectionBody(m_catBox);
    m_rigId->setFixedWidth(130);
    catCol->addLayout(line({cell(QStringLiteral("Hamlib rig ID"), idRow), cell(QStringLiteral("Baud rate"), m_baud, 150),
                            cell(QStringLiteral("PTT"), m_ptt, 110)}));
    catCol->addWidget(cell(QStringLiteral("Extra Hamlib settings (optional)"), m_rigConf));
    auto *catFlags = new QHBoxLayout;
    catFlags->addWidget(m_pttOnly); catFlags->addSpacing(24); catFlags->addWidget(m_primeRig); catFlags->addStretch(1);
    catCol->addLayout(catFlags);
    catCol->addLayout(testRow);
    catCol->addWidget(m_catResult);
    catCol->addWidget(hint(QStringLiteral(
        "Test CAT opens this radio's own interface (the USB device picked above), reads the frequency once and closes it. "
        "Test PTT keys this radio on its own interface: it puts the rig ON AIR - use a dummy load or a clear frequency; "
        "click again to stop, and it releases by itself after 10 seconds. Neither is possible while a mode is using this radio. "
        "The tests use what the form shows now, saved or not.")));

    // ---- VARA FM ----------------------------------------------------------------
    const QJsonObject vf = d.value("varafm").toObject();
    m_varaBox = new QGroupBox(QStringLiteral("VARA FM"));
    m_varaBox->setCheckable(true);
    m_varaBox->setChecked(d.contains("varafm"));
    m_varaRig = new QLineEdit(vf.value("rig").toString());
    m_varaRig->setPlaceholderText(QStringLiteral("VARA rig number, e.g. 52"));
    m_varaPort = new QLineEdit(vf.value("pttPort").toString());
    m_varaPort->setPlaceholderText(QStringLiteral("COM port, e.g. COM10"));
    m_varaVia = choice({{"(not set)", ""}, {"0 (VOX)", "0"}, {"1 (CAT)", "1"}, {"2 (COM RTS/DTR)", "2"}, {"3 (CM108)", "3"}},
                       vf.value("pttVia").toString());
    m_varaBaud = new QLineEdit(vf.value("baud").toString());
    m_varaBaud->setPlaceholderText(QStringLiteral("e.g. 38400"));
    m_varaDtr = choice({{"(not set)", ""}, {"0", "0"}, {"1", "1"}}, vf.value("dtr").toString());
    m_varaRts = choice({{"(not set)", ""}, {"0", "0"}, {"1", "1"}}, vf.value("rts").toString());
    m_detect = new QPushButton(QStringLiteral("Detect COM"));
    m_detect->setObjectName(QStringLiteral("secondary"));
    auto *portRow = new QHBoxLayout; portRow->addWidget(m_varaPort, 1); portRow->addWidget(m_detect);
    m_varaResult = new QLabel; m_varaResult->setWordWrap(true); m_varaResult->setVisible(false);
    auto *varaCol = sectionBody(m_varaBox);
    varaCol->addLayout(line({cell(QStringLiteral("Rig"), m_varaRig, 110), cell(QStringLiteral("PTT port"), portRow),
                             cell(QStringLiteral("PTT via"), m_varaVia, 190)}));
    varaCol->addLayout(line({cell(QStringLiteral("Baud rate"), m_varaBaud, 110), cell(QStringLiteral("DTR"), m_varaDtr, 110),
                             cell(QStringLiteral("RTS"), m_varaRts, 110)}));
    varaCol->addWidget(m_varaResult);
    varaCol->addWidget(hint(QStringLiteral("Detect COM finds which Wine COM port reaches this radio. COM10 is the LiaisonOS "
                                           "standard and is pointed at this radio each time VARA FM starts on it.")));

    // ---- Bluetooth --------------------------------------------------------------
    const QJsonObject bt = d.value("bluetooth").toObject();
    m_btBox = new QGroupBox(QStringLiteral("Bluetooth TNC"));
    m_btBox->setCheckable(true);
    m_btBox->setChecked(d.contains("bluetooth"));
    m_btName = new QLineEdit(bt.value("deviceName").toString());
    m_btName->setPlaceholderText(QStringLiteral("Device name, e.g. TH-D74"));
    m_btDevice = fullCombo(40);
    m_btChannel = choice({{"1", "1"}, {"2", "2"}}, bt.value("channel").toVariant().toString());
    m_btNote = hint();
    connect(m_btDevice, QOverload<int>::of(&QComboBox::activated), this, [this](int) {
        m_btTouched = true; m_btAuto = false;          // the operator chose: nothing is selected for him any more
        const QString mac = m_btDevice->currentData().toString();
        const QString name = m_probe->presence().btNames.value(mac.toLower());
        if (!name.isEmpty() && m_btName->text().trimmed().isEmpty()) m_btName->setText(name);
    });
    auto *btCol = sectionBody(m_btBox);
    btCol->addWidget(cell(QStringLiteral("Device (paired with this computer)"), m_btDevice));
    btCol->addWidget(m_btNote);
    btCol->addLayout(line({cell(QStringLiteral("Name"), m_btName), cell(QStringLiteral("Channel"), m_btChannel, 90)}, true));

    // ---- audio levels -------------------------------------------------------------
    const AudioView av = RadioStore::audioView(d);
    m_audioBox = new QGroupBox(QStringLiteral("Audio levels"));
    m_audioBox->setCheckable(true);
    m_audioBox->setChecked(d.contains("audio") || !m_radio.saved);
    m_audOut = percent(av.out); m_audIn = percent(av.in); m_audMon = percent(av.monitor);
    m_audAgc = choice({{"Leave as it is", ""}, {"Off", "off"}, {"On", "on"}}, av.agc);
    m_audCtl = choice({{"Speaker", "Speaker"}, {"PCM", "PCM"}}, av.outControl);
    m_audOwn = hint(av.ownScript.isEmpty() ? QString()
        : QStringLiteral("This radio uses a script of your own for its levels (%1). It is kept; set a level here to replace it.").arg(av.ownScript));
    m_audOwn->setVisible(!av.ownScript.isEmpty());
    auto *audCol = sectionBody(m_audioBox);
    audCol->addLayout(line({cell(QStringLiteral("Output to radio (TX)"), m_audOut, 130),
                            cell(QStringLiteral("Output control"), m_audCtl, 120),
                            cell(QStringLiteral("Input from radio (RX)"), m_audIn, 130),
                            cell(QStringLiteral("Mic monitor (0 = off)"), m_audMon, 130),
                            cell(QStringLiteral("Automatic gain"), m_audAgc, 150)}));
    audCol->addWidget(hint(QStringLiteral("These are the levels applied to this radio's own sound card each time a mode starts "
                                          "on it. What you see here is what is set. With every level on \"leave as it is\", the "
                                          "sound card is not touched. With this section unticked, the standard levels are applied "
                                          "(output 42 %, monitor 52 %, input 31 %, automatic gain off).")));
    audCol->addWidget(m_audOwn);

    // ---- notes ----------------------------------------------------------------------
    m_notes = new QPlainTextEdit(linesOf(d.value("notes")).join('\n'));
    m_notes->setPlaceholderText(QStringLiteral("Radio menu settings, one per line"));
    m_notes->setMinimumHeight(90);
    m_fieldNotes = new QPlainTextEdit(linesOf(d.value("fieldNotes")).join('\n'));
    m_fieldNotes->setPlaceholderText(QStringLiteral("Your own notes from the field, one per line"));
    m_fieldNotes->setMinimumHeight(90);
    auto *notesBox = new QGroupBox(QStringLiteral("Notes"));
    auto *notesLay = new QHBoxLayout(notesBox);
    notesLay->setSpacing(14);
    notesLay->addWidget(cell(QStringLiteral("Radio settings"), m_notes), 1);
    notesLay->addWidget(cell(QStringLiteral("Field notes"), m_fieldNotes), 1);

    // ---- the form scrolls; the radio's name and the buttons stay in view ------------
    auto *inner = new QWidget;
    auto *form = new QVBoxLayout(inner);
    form->addWidget(idBox);
    form->addWidget(ifBox);
    form->addWidget(m_catBox);
    form->addWidget(m_audioBox);
    form->addWidget(m_varaBox);
    form->addWidget(m_btBox);
    form->addWidget(notesBox);
    form->addStretch(1);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(inner);

    m_error = new QLabel; m_error->setWordWrap(true); m_error->setVisible(false);
    m_error->setStyleSheet(QStringLiteral("background:#3a1414;color:#ffd7d7;border:1px solid #cc4444;"
                                          "border-radius:6px;padding:8px;"));

    auto *save = new QPushButton(QStringLiteral("Save"));
    auto *cancel = new QPushButton(QStringLiteral("Cancel"));
    cancel->setObjectName(QStringLiteral("secondary"));
    auto *removeBtn = new QPushButton(QStringLiteral("Remove this radio"));
    removeBtn->setObjectName(QStringLiteral("danger"));
    removeBtn->setVisible(m_radio.saved);
    connect(save, &QPushButton::clicked, this, &RadioEditor::onSave);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(removeBtn, &QPushButton::clicked, this, &RadioEditor::onRemove);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(removeBtn); buttons->addStretch(1); buttons->addWidget(cancel); buttons->addWidget(save);

    auto *root = new QVBoxLayout(this);
    root->addWidget(heading);
    root->addWidget(scroll, 1);
    root->addWidget(m_error);
    root->addLayout(buttons);

    // VARA FM is a VHF/UHF matter: the section only exists for a radio that
    // has VHF or UHF ticked, and comes and goes with those two boxes.
    auto varaFollowsBands = [this] { m_varaBox->setVisible(m_vhf->isChecked() || m_uhf->isChecked()); };
    connect(m_vhf, &QCheckBox::toggled, this, varaFollowsBands);
    connect(m_uhf, &QCheckBox::toggled, this, varaFollowsBands);
    varaFollowsBands();

    // ---- the tests' wiring ------------------------------------------------------------
    connect(m_testCat, &QPushButton::clicked, this, [this] {
        showResult(m_catResult, true, QStringLiteral("Testing CAT…")); m_tools->testCat(target()); });
    connect(m_diag, &QPushButton::clicked, this, [this] {
        showResult(m_catResult, true, QStringLiteral("Running the diagnostic (up to 12 seconds)…")); m_tools->diagnostic(target()); });
    connect(m_testPtt, &QPushButton::clicked, this, [this] {
        if (m_tools->pttIsOn()) { m_tools->pttOff(); return; }
        showResult(m_catResult, true, QStringLiteral("Keying the radio…")); m_tools->pttOn(target()); });
    connect(m_find, &QPushButton::clicked, this, [this] {
        showResult(m_catResult, true, QStringLiteral("Reading Hamlib's list of radios…")); m_tools->findModels(); });
    connect(m_detect, &QPushButton::clicked, this, [this] {
        QString com;
        const QString msg = RigTools::detectVaraCom(m_radio.saved ? m_radio.data.value("id").toString() : QString(), selectedNode(), &com);
        if (!com.isEmpty() && m_varaPort->text().trimmed().isEmpty()) m_varaPort->setText(com);
        showResult(m_varaResult, !com.isEmpty(), msg);
    });
    connect(m_tools, &RigTools::catResult, this, [this](bool ok, const QString &m) { showResult(m_catResult, ok, m); });
    connect(m_tools, &RigTools::diagResult, this, [this](bool ok, const QString &m) { showResult(m_catResult, ok, m); });
    connect(m_tools, &RigTools::pttChanged, this, [this](bool on, bool ok, const QString &m) {
        showResult(m_catResult, ok, m);
        m_testPtt->setText(on ? QStringLiteral("STOP — transmitting") : QStringLiteral("Test PTT"));
        m_testPtt->setObjectName(on ? QStringLiteral("danger") : QStringLiteral("secondary"));
        m_testPtt->setStyleSheet(QString()); m_testPtt->style()->unpolish(m_testPtt); m_testPtt->style()->polish(m_testPtt);
        syncToolButtons();
    });
    connect(m_tools, &RigTools::modelsReady, this, [this](const QList<RigModel> &models, const QString &err) {
        if (!err.isEmpty()) { showResult(m_catResult, false, err); return; }
        m_catResult->setVisible(false);
        pickModel(models);
    });
    connect(m_tools, &RigTools::busyChanged, this, [this] { syncToolButtons(); });

    fillUsb(); fillSound(); fillBluetooth();
    connect(m_usb, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { syncInterface(); });
    connect(m_usb, QOverload<int>::of(&QComboBox::activated), this, [this](int) {
        m_usbTouched = true; m_usbAuto = false;        // the operator chose: nothing is selected for him any more
        fillUsb();                                     // (the "selected for you" note goes away)
    });
    syncInterface();
    if (highlightDevice)
        m_usbNote->setText(QStringLiteral("This radio's USB device was not detected on this computer. "
                                          "Pick the USB device that is connected, then Save."));

    const QScreen *scr = QGuiApplication::primaryScreen();
    const int maxH = scr ? scr->availableGeometry().height() - 60 : 760;
    resize(900, qMin(820, maxH));

    // From here on, every setting is compared with what it is at this moment.
    track(m_vendor, QStringLiteral("Brand"));
    track(m_model, QStringLiteral("Model"));
    track(m_hf, QStringLiteral("Band HF"));
    track(m_vhf, QStringLiteral("Band VHF"));
    track(m_uhf, QStringLiteral("Band UHF"));
    track(m_enabled, QStringLiteral("Radio enabled"));
    track(m_usb, QStringLiteral("USB device"));
    track(m_sound, QStringLiteral("Sound interface"));
    track(m_kiss, QStringLiteral("Own KISS TNC on USB"));
    track(m_kissBaud, QStringLiteral("KISS baud rate"));
    track(m_catBox, QStringLiteral("CAT control (section)"));
    track(m_rigId, QStringLiteral("Hamlib rig ID"), m_catBox);
    track(m_baud, QStringLiteral("CAT baud rate"), m_catBox);
    track(m_ptt, QStringLiteral("PTT"), m_catBox);
    track(m_rigConf, QStringLiteral("Extra Hamlib settings"), m_catBox);
    track(m_pttOnly, QStringLiteral("PTT only"), m_catBox);
    track(m_primeRig, QStringLiteral("Prime the radio before use"), m_catBox);
    track(m_varaBox, QStringLiteral("VARA FM (section)"));
    track(m_varaRig, QStringLiteral("VARA FM rig"), m_varaBox);
    track(m_varaPort, QStringLiteral("VARA FM PTT port"), m_varaBox);
    track(m_varaVia, QStringLiteral("VARA FM PTT via"), m_varaBox);
    track(m_varaBaud, QStringLiteral("VARA FM baud rate"), m_varaBox);
    track(m_varaDtr, QStringLiteral("VARA FM DTR"), m_varaBox);
    track(m_varaRts, QStringLiteral("VARA FM RTS"), m_varaBox);
    track(m_btBox, QStringLiteral("Bluetooth TNC (section)"));
    track(m_btDevice, QStringLiteral("Bluetooth device"), m_btBox);
    track(m_btName, QStringLiteral("Bluetooth name"), m_btBox);
    track(m_btChannel, QStringLiteral("Bluetooth channel"), m_btBox);
    track(m_audioBox, QStringLiteral("Audio levels (section)"));
    track(m_audOut, QStringLiteral("Output to radio (TX)"), m_audioBox);
    track(m_audCtl, QStringLiteral("Output control"), m_audioBox);
    track(m_audIn, QStringLiteral("Input from radio (RX)"), m_audioBox);
    track(m_audMon, QStringLiteral("Mic monitor"), m_audioBox);
    track(m_audAgc, QStringLiteral("Automatic gain"), m_audioBox);
    track(m_notes, QStringLiteral("Radio settings (notes)"));
    track(m_fieldNotes, QStringLiteral("Field notes"));

    // The obvious device is selected only now, AFTER every setting was noted:
    // it is framed like any other change, and Save lists it.
    // Only for a radio being ADDED: a radio already saved is never given a
    // device it did not have.
    m_autoReady = !m_radio.saved && !highlightDevice;
    connect(m_enabled, &QCheckBox::clicked, this, [this] { m_enabledTouched = true; m_enabledAuto = false; });
    if (m_autoReady) devicesChanged();
}

// ---------------------------------------------------------------------------
// what was changed since the form opened
// ---------------------------------------------------------------------------
QString RadioEditor::valueOf(const QWidget *w)
{
    if (auto *x = qobject_cast<const QLineEdit *>(w))      return x->text().trimmed();
    if (auto *x = qobject_cast<const QComboBox *>(w)) {
        // A device list rewords its lines while devices come and go ("IN USE
        // by ..."): the stored value is compared, never the wording.
        const QVariant d = x->currentData();
        return d.isValid() ? d.toString().trimmed() : x->currentText().trimmed();
    }
    if (auto *x = qobject_cast<const QSpinBox *>(w))       return x->text().trimmed();
    if (auto *x = qobject_cast<const QCheckBox *>(w))      return x->isChecked() ? QStringLiteral("on") : QStringLiteral("off");
    if (auto *x = qobject_cast<const QGroupBox *>(w))      return x->isChecked() ? QStringLiteral("on") : QStringLiteral("off");
    if (auto *x = qobject_cast<const QPlainTextEdit *>(w)) return x->toPlainText().trimmed();
    return QString();
}

QString RadioEditor::shownOf(const QWidget *w)
{
    if (auto *x = qobject_cast<const QComboBox *>(w)) return x->currentText().trimmed();
    return valueOf(w);
}

void RadioEditor::track(QWidget *w, const QString &label, QGroupBox *section)
{
    if (!w) return;
    m_tracked.append({w, label, valueOf(w), shownOf(w), section});
    if (auto *x = qobject_cast<QLineEdit *>(w))           connect(x, &QLineEdit::textChanged, this, [this] { markChanges(); });
    else if (auto *x = qobject_cast<QComboBox *>(w))      connect(x, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { markChanges(); });
    else if (auto *x = qobject_cast<QSpinBox *>(w))       connect(x, QOverload<int>::of(&QSpinBox::valueChanged), this, [this] { markChanges(); });
    else if (auto *x = qobject_cast<QCheckBox *>(w))      connect(x, &QCheckBox::toggled, this, [this] { markChanges(); });
    else if (auto *x = qobject_cast<QGroupBox *>(w))      connect(x, &QGroupBox::toggled, this, [this] { markChanges(); });
    else if (auto *x = qobject_cast<QPlainTextEdit *>(w)) connect(x, &QPlainTextEdit::textChanged, this, [this] { markChanges(); });
}

void RadioEditor::markChanges()
{
    // The orange frame comes from the application's style ([changed="true"]).
    for (const Tracked &t : m_tracked) {
        const bool changed = valueOf(t.w) != t.base;
        if (t.w->property("changed").toBool() == changed) continue;
        t.w->setProperty("changed", changed);
        t.w->style()->unpolish(t.w); t.w->style()->polish(t.w);
        t.w->update();
    }
}

QStringList RadioEditor::changes() const
{
    auto shown = [](QString v) {
        v.replace('\n', QStringLiteral(" / "));
        if (v.isEmpty()) v = QStringLiteral("(empty)");
        return v.size() > 60 ? v.left(57) + QStringLiteral("...") : v;
    };
    QStringList out;
    for (const Tracked &t : m_tracked) {
        const QString now = valueOf(t.w);
        if (now == t.base) continue;
        // a setting inside a section that is switched off is not written: the
        // section's own line ("... (section): on -> off") says what happens
        if (t.section && !t.section->isChecked()) continue;
        if (qobject_cast<const QPlainTextEdit *>(t.w)) out << t.label + QStringLiteral(": the text was changed");
        else out << QStringLiteral("%1:  %2  \u2192  %3").arg(t.label, shown(t.baseShown), shown(shownOf(t.w)));
    }
    return out;
}

// ---------------------------------------------------------------------------
// the three device lists - refilled live, the selection kept
// ---------------------------------------------------------------------------
void RadioEditor::fillUsb()
{
    const QString keep = m_usb->count() ? m_usb->currentData().toString() : QStringLiteral("?first");
    const QJsonObject savedUsb = m_radio.data.value("usb").toObject();
    const bool hasSaved = !RadioStore::usbKeys(savedUsb).isEmpty();
    const QList<UsbDevice> devs = m_probe->presence().usb;

    m_usb->blockSignals(true);
    m_usb->clear();
    m_usb->addItem(QStringLiteral("— none —"), QStringLiteral("none"));
    int mine = -1;
    QList<int> freeLines;                      // the lines that read FREE
    // Which present device is this radio's? The one with the SAME by-id name.
    // (Some radios show two ports under one serial number - FT-710, FT-991A -
    // and only the by-id name tells the CAT port from the other.) The serial
    // number alone is only trusted when no by-id name matches.
    bool exactById = false;
    for (const UsbDevice &dev : devs)
        if (hasSaved && !savedUsb.value("by_id").toString().trimmed().isEmpty()
            && dev.byId == savedUsb.value("by_id").toString().trimmed()) exactById = true;
    for (const UsbDevice &dev : devs) {
        QStringList users;                     // who already uses it comes FIRST on the line
        for (const Radio &r : m_store->usersOf(QJsonObject{{"usb", dev.toJson()}}, m_radio.saved ? m_radio.file : QString()))
            users << r.name() + (RadioStore::isEnabled(r.data) ? QString() : QStringLiteral(" (disabled)"));
        // Say the truth about each adapter: it is THIS radio's, or another
        // radio's, or nobody's. "FREE" is only said when nobody has it.
        const bool own = hasSaved && (exactById ? dev.byId == savedUsb.value("by_id").toString().trimmed()
                                                 : RadioStore::usbPresent(savedUsb, {dev}));
        QString lead;
        if (own)                  lead = users.isEmpty() ? QStringLiteral("THIS RADIO")
                                                         : QStringLiteral("THIS RADIO, also ") + users.join(", ");
        else if (users.isEmpty()) lead = QStringLiteral("FREE");
        else                      lead = QStringLiteral("IN USE by ") + users.join(", ");
        m_usb->addItem(lead + QStringLiteral("  —  ") + dev.label(), QStringLiteral("dev:") + dev.byId);
        if (!own && users.isEmpty()) freeLines << m_usb->count() - 1;
        if (own && mine < 0) mine = m_usb->count() - 1;
    }
    QString note;
    if (hasSaved && mine < 0) {
        m_usb->addItem(QStringLiteral("[saved] %1 (not detected on this computer)")
                           .arg(savedUsb.value("name").toString(savedUsb.value("serial").toString())),
                       QStringLiteral("saved"));
        mine = m_usb->count() - 1;
        note = QStringLiteral("The device this radio is bound to is not connected now.");
    } else if (mine >= 0) {
        note = QStringLiteral("This is the device this radio is bound to.");
    } else if (devs.isEmpty()) {
        note = QStringLiteral("No USB radio interface is connected to this computer right now.");
    }
    // No "rescan" button: the list is redone by itself the moment a device is
    // plugged in or unplugged - and the form says so.
    note += (note.isEmpty() ? QString() : QStringLiteral("  "))
          + QStringLiteral("This list updates by itself when a device is plugged in or unplugged (%1 device(s) seen now).").arg(devs.size());
    int idx = (keep == QLatin1String("?first")) ? qMax(0, mine) : m_usb->findData(keep);
    if (idx < 0) idx = qMax(0, mine);          // the selected device was unplugged
    // The obvious one: this radio has no device yet, it is a radio that uses a
    // USB adapter, the operator has not touched the list, and exactly ONE
    // device is FREE. Two FREE devices: nothing is selected. A selection made
    // here is taken back if a second FREE device shows up.
    const bool wantsUsb = !m_radio.data.contains("bluetooth")
                       && m_radio.data.value("audio_usb").toObject().value("port_path").toString().trimmed().isEmpty();
    if (m_autoReady && !m_usbTouched && !hasSaved && wantsUsb
        && (m_usbAuto || m_usb->itemData(idx).toString() == QLatin1String("none"))) {
        m_usbAuto = freeLines.size() == 1;
        idx = m_usbAuto ? freeLines.first() : 0;
        if (m_usbAuto)
            note = QStringLiteral("Selected for you: it is the only FREE USB device on this computer. "
                                  "Check it, then Save.  ") + note;
    }
    m_usb->setCurrentIndex(idx);
    m_usb->blockSignals(false);
    m_usbNote->setText(note);
}

void RadioEditor::fillSound()
{
    const QString keep = m_sound->count() ? m_sound->currentData().toString() : QStringLiteral("?first");
    const QJsonObject saved = m_radio.data.value("audio_usb").toObject();
    const QString savedPort = saved.value("port_path").toString().trimmed();

    m_sound->blockSignals(true);
    m_sound->clear();
    m_sound->addItem(QStringLiteral("— none —"), QStringLiteral("none"));
    int mine = -1;
    for (const SoundCard &c : m_probe->presence().sound) {
        QStringList users;
        // (with the devices present: a sound card that is the sound chip of another radio's CAT adapter is THAT radio's)
        for (const Radio &r : m_store->usersOf(QJsonObject{{"audio_usb", c.toJson()}}, m_radio.saved ? m_radio.file : QString(), &m_probe->presence()))
            users << r.name() + (RadioStore::isEnabled(r.data) ? QString() : QStringLiteral(" (disabled)"));
        const bool own = !savedPort.isEmpty() && c.portPath == savedPort;
        QString lead;
        if (own)                  lead = users.isEmpty() ? QStringLiteral("THIS RADIO")
                                                         : QStringLiteral("THIS RADIO, also ") + users.join(", ");
        else if (users.isEmpty()) lead = QStringLiteral("FREE");
        else                      lead = QStringLiteral("IN USE by ") + users.join(", ");
        m_sound->addItem(lead + QStringLiteral("  —  ") + c.name + QStringLiteral("  @") + c.portPath, QStringLiteral("port:") + c.portPath);
        if (own) mine = m_sound->count() - 1;
    }
    if (!savedPort.isEmpty() && mine < 0) {
        m_sound->addItem(QStringLiteral("[saved] %1 (not plugged in now)").arg(saved.value("name").toString(savedPort)),
                         QStringLiteral("saved"));
        mine = m_sound->count() - 1;
    }
    int idx = (keep == QLatin1String("?first")) ? qMax(0, mine) : m_sound->findData(keep);
    if (idx < 0) idx = qMax(0, mine);
    m_sound->setCurrentIndex(idx);
    m_sound->blockSignals(false);
}

void RadioEditor::fillBluetooth()
{
    const Presence &p = m_probe->presence();
    const QString savedMac = m_radio.data.value("bluetooth").toObject().value("mac").toString().trimmed();
    const QString keep = m_btDevice->count() ? m_btDevice->currentData().toString() : savedMac;

    m_btDevice->blockSignals(true);
    m_btDevice->clear();
    m_btDevice->addItem(QStringLiteral("— none —"), QString());
    QStringList macs = p.btNames.keys();
    // The name this radio's model gives itself over Bluetooth ("TH-D75"),
    // compared without case, dashes or spaces.
    auto plain = [](QString s) { s = s.toLower(); s.remove(QRegularExpression(QStringLiteral("[^a-z0-9]"))); return s; };
    const QString wanted = plain(m_radio.data.value("bluetooth").toObject().value("deviceName").toString());
    QList<int> sameName;                       // paired, used by no radio, and named like this radio
    for (const QString &mac : macs) {
        // PAIRED is what this list holds. "Connected" is another thing and is
        // only said when a live link is really there.
        const QString live = p.btConnected.contains(mac) ? QStringLiteral(" — connected now") : QString();
        // one Bluetooth device, one enabled radio: say who already has it
        QStringList users;
        for (const Radio &r : m_store->usersOf(QJsonObject{{"bluetooth", QJsonObject{{"mac", mac}}}}, m_radio.saved ? m_radio.file : QString()))
            users << r.name() + (RadioStore::isEnabled(r.data) ? QString() : QStringLiteral(" (disabled)"));
        const QString lead = users.isEmpty() ? QString() : QStringLiteral("IN USE by ") + users.join(", ") + QStringLiteral("  —  ");
        m_btDevice->addItem(lead + QStringLiteral("%1  (%2)  — paired%3").arg(p.btNames.value(mac), mac.toUpper(), live), mac.toUpper());
        if (users.isEmpty() && wanted.size() >= 3 && plain(p.btNames.value(mac)).contains(wanted))
            sameName << m_btDevice->count() - 1;
    }
    if (!savedMac.isEmpty() && !p.btPaired.contains(savedMac.toLower()))
        m_btDevice->addItem(QStringLiteral("[saved] %1 (not paired with this computer)").arg(savedMac.toUpper()), savedMac.toUpper());
    int idx = keep.isEmpty() ? 0 : m_btDevice->findData(keep.toUpper());
    idx = qMax(0, idx);
    // The obvious one: this radio has no Bluetooth device yet, the operator
    // has not touched the list, and exactly ONE paired device that no radio
    // uses carries this model's name. Two of them: nothing is selected.
    bool selectedForYou = false;
    if (m_autoReady && !m_btTouched && savedMac.isEmpty() && m_btBox->isChecked()
        && (m_btAuto || idx == 0)) {
        m_btAuto = sameName.size() == 1;
        idx = m_btAuto ? sameName.first() : 0;
        selectedForYou = m_btAuto;
    }
    m_btDevice->setCurrentIndex(idx);
    m_btDevice->blockSignals(false);

    QString note;
    if (!p.btKnown)
        note = QStringLiteral("The Bluetooth pairings could not be read on this computer (bluetoothctl).");
    else if (macs.isEmpty())
        note = QStringLiteral("No Bluetooth device is paired with this computer. Pair the radio in the Bluetooth settings first.");
    else
        note = QStringLiteral("The list shows the devices PAIRED with this computer. Paired does not mean connected: "
                              "the link is made when a mode starts on this radio.");
    if (selectedForYou)
        note = QStringLiteral("Selected for you: it is the only paired device named like this radio that no radio uses. "
                              "Check it, then Save.  ") + note;
    m_btNote->setText(note);
}

void RadioEditor::syncInterface()
{
    // A CAT adapter is the radio's identity and its sound card follows it: the
    // sound interface is only picked for a radio that has no USB adapter.
    const bool noUsb = m_usb->currentData().toString() == QLatin1String("none");
    m_sound->setEnabled(noUsb);
    m_soundNote->setText(noUsb
        ? QStringLiteral("Identified by the USB port it is plugged into: move it to another port and it must be picked again.")
        : QStringLiteral("Not used: this radio has a USB adapter, and its sound card is the one that sits with that adapter."));
}

void RadioEditor::devicesChanged()
{
    fillUsb(); fillSound(); fillBluetooth(); syncInterface();
    // A device selected for the operator comes with "Radio enabled" ticked, so
    // that Save is all that is left to do. If that selection is taken back,
    // so is the tick - unless the operator set the box himself.
    const bool selected = m_usbAuto || m_btAuto;
    if (selected && !m_enabledTouched && !m_enabled->isChecked()) { m_enabledAuto = true; m_enabled->setChecked(true); }
    else if (!selected && m_enabledAuto) { m_enabledAuto = false; m_enabled->setChecked(false); }
    // (the lists are refilled without signals: a device selected for the
    // operator must still get its frame)
    if (m_autoReady && (m_usbAuto || m_btAuto || m_usb->property("changed").toBool()
                        || m_btDevice->property("changed").toBool())) markChanges();
}

// ---------------------------------------------------------------------------
// the tests
// ---------------------------------------------------------------------------
QString RadioEditor::selectedNode() const
{
    const QString sel = m_usb->currentData().toString();
    if (!sel.startsWith(QLatin1String("dev:"))) return QString();      // none, or saved-but-absent
    for (const UsbDevice &dev : m_probe->presence().usb)
        if (dev.byId == sel.mid(4)) return dev.node;
    return QString();
}

RigTools::Target RadioEditor::target() const
{
    RigTools::Target t;
    t.device = selectedNode();
    t.rigId = m_rigId->text().trimmed();
    t.baud = m_baud->currentData().toString();
    t.ptt = m_ptt->currentData().toString();
    t.conf = m_rigConf->text().trimmed();
    t.vendor = m_vendor->text().trimmed();
    t.model = m_model->text().trimmed();
    return t;
}

void RadioEditor::showResult(QLabel *where, bool ok, const QString &text)
{
    where->setStyleSheet(ok
        ? QStringLiteral("background:#16301a;color:#d7ffd9;border:1px solid #3f8f4f;border-radius:6px;padding:6px;")
        : QStringLiteral("background:#3a1414;color:#ffd7d7;border:1px solid #cc4444;border-radius:6px;padding:6px;"));
    where->setText(text);
    where->setVisible(!text.isEmpty());
}

void RadioEditor::syncToolButtons()
{
    // One test at a time; while PTT is on, only its own STOP stays live.
    const bool idle = !m_tools->busy() && !m_tools->pttIsOn();
    m_testCat->setEnabled(idle); m_diag->setEnabled(idle); m_find->setEnabled(idle);
    m_testPtt->setEnabled(idle || m_tools->pttIsOn());
}

void RadioEditor::pickModel(const QList<RigModel> &models)
{
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Find the radio in Hamlib"));
    auto *filter = new QLineEdit;
    filter->setPlaceholderText(QStringLiteral("Type part of the brand or model, e.g. ft-897"));
    filter->setText(m_model->text().section(' ', 0, 0));
    auto *list = new QListWidget;
    auto fill = [&models, list](const QString &q) {
        list->clear();
        for (const RigModel &m : models) {
            const QString line = QStringLiteral("%1   %2%3").arg(m.id, -6).arg(m.label, m.status.isEmpty() ? QString() : "   (" + m.status + ")");
            if (!q.trimmed().isEmpty() && !line.contains(q.trimmed(), Qt::CaseInsensitive)) continue;
            auto *it = new QListWidgetItem(line); it->setData(Qt::UserRole, m.id); list->addItem(it);
        }
    };
    fill(filter->text());
    connect(filter, &QLineEdit::textChanged, &dlg, fill);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(list, &QListWidget::itemDoubleClicked, &dlg, &QDialog::accept);
    auto *lay = new QVBoxLayout(&dlg);
    lay->addWidget(filter); lay->addWidget(list, 1); lay->addWidget(bb);
    dlg.resize(560, 460);
    if (dlg.exec() == QDialog::Accepted && list->currentItem())
        m_rigId->setText(list->currentItem()->data(Qt::UserRole).toString());
}

void RadioEditor::done(int r)
{
    m_tools->pttOff();                               // never leave the form with the radio keyed
    QDialog::done(r);
}

void RadioEditor::say(const QString &text)
{
    m_error->setText(text);
    m_error->setVisible(!text.isEmpty());
}

// ---------------------------------------------------------------------------
// what the form says -> the radio's file, changed key by key
// ---------------------------------------------------------------------------
static void setOrRemove(QJsonObject &o, const char *key, const QString &value)
{
    if (value.trimmed().isEmpty()) o.remove(QLatin1String(key));
    else                           o[QLatin1String(key)] = value.trimmed();
}

static QJsonArray toLines(const QPlainTextEdit *e)
{
    QJsonArray a;
    for (const QString &ln : e->toPlainText().split('\n'))
        if (!ln.trimmed().isEmpty()) a.append(ln.trimmed());
    return a;
}

QJsonObject RadioEditor::collect(QString *err) const
{
    QJsonObject d = m_radio.data;                     // start from the radio's own file
    d["vendor"] = m_vendor->text().trimmed();
    d["model"]  = m_model->text().trimmed();
    QJsonArray bands;
    if (m_hf->isChecked()) bands.append("HF");
    if (m_vhf->isChecked()) bands.append("VHF");
    if (m_uhf->isChecked()) bands.append("UHF");
    d["bands"] = bands;
    d["enabled"] = m_enabled->isChecked();

    // interface
    const QString usb = m_usb->currentData().toString();
    if (usb == QLatin1String("none")) {
        d.remove("usb");
    } else if (usb.startsWith(QLatin1String("dev:"))) {
        for (const UsbDevice &dev : m_probe->presence().usb)
            if (dev.byId == usb.mid(4)) { d["usb"] = dev.toJson(); break; }
    }                                                 // "saved": the block stays as it is
    const QString snd = m_sound->currentData().toString();
    if (snd == QLatin1String("none")) {
        d.remove("audio_usb");
    } else if (snd.startsWith(QLatin1String("port:"))) {
        for (const SoundCard &c : m_probe->presence().sound)
            if (c.portPath == snd.mid(5)) { d["audio_usb"] = c.toJson(); break; }
    }
    if (m_kiss->isChecked()) d["kiss_usb"] = QJsonObject{{"baud", m_kissBaud->currentData().toString().toInt()}};
    else                     d.remove("kiss_usb");

    // CAT
    if (m_catBox->isChecked()) {
        QJsonObject rc = m_radio.data.value("rigctrl").toObject();
        const QString id = m_rigId->text().trimmed();
        if (id.isEmpty()) { if (err) *err = QStringLiteral("CAT control is ticked: the Hamlib rig ID is required."); return d; }
        rc["id"] = id;
        rc["ptt"] = m_ptt->currentData().toString();
        setOrRemove(rc, "baud", m_baud->currentData().toString());
        setOrRemove(rc, "conf", m_rigConf->text());
        if (m_pttOnly->isChecked()) rc["pttOnly"] = QStringLiteral("true"); else rc.remove("pttOnly");
        if (m_primeRig->isChecked()) rc["primeRig"] = true; else rc.remove("primeRig");
        d["rigctrl"] = rc;
        d.remove("cat");
    } else {
        d.remove("rigctrl");
        d["cat"] = false;                             // "this radio has no CAT" for the dashboard
    }

    // VARA FM - only touched while its section is on screen (VHF or UHF
    // ticked). With neither ticked, whatever the radio's file holds is kept.
    if (!(m_vhf->isChecked() || m_uhf->isChecked())) {
        // not shown: left exactly as it is
    } else if (m_varaBox->isChecked()) {
        QJsonObject vf = m_radio.data.value("varafm").toObject();
        setOrRemove(vf, "rig", m_varaRig->text());
        setOrRemove(vf, "pttPort", m_varaPort->text());
        setOrRemove(vf, "pttVia", m_varaVia->currentData().toString());
        setOrRemove(vf, "baud", m_varaBaud->text());
        setOrRemove(vf, "dtr", m_varaDtr->currentData().toString());
        setOrRemove(vf, "rts", m_varaRts->currentData().toString());
        if (vf.isEmpty()) d.remove("varafm"); else d["varafm"] = vf;
    } else {
        d.remove("varafm");
    }

    // Bluetooth
    if (m_btBox->isChecked()) {
        QJsonObject bt = m_radio.data.value("bluetooth").toObject();
        bt["deviceName"] = m_btName->text().trimmed();
        bt["channel"] = m_btChannel->currentData().toString();
        bt["mac"] = m_btDevice->currentData().toString();
        d["bluetooth"] = bt;
    } else {
        d.remove("bluetooth");
    }

    // audio levels
    if (m_audioBox->isChecked()) {
        AudioView v;
        v.out = m_audOut->value(); v.in = m_audIn->value(); v.monitor = m_audMon->value();
        v.agc = m_audAgc->currentData().toString();
        v.outControl = m_audCtl->currentData().toString();
        const QJsonObject lv = RadioStore::audioLevels(v);
        if (!lv.isEmpty()) d["audio"] = QJsonObject{{"levels", lv}};
        else if (RadioStore::audioView(m_radio.data).ownScript.isEmpty())
            // Every level on "leave as it is": stored as that choice, so the
            // sound card is left alone (no block at all meant the STANDARD
            // levels were applied at the next mode start).
            d["audio"] = QJsonObject{{"levels", QJsonObject{{"leave", true}}}};
        // (an own script with no level set here stays as it is)
    } else {
        d.remove("audio");
    }

    d["notes"] = toLines(m_notes);
    const QJsonArray fn = toLines(m_fieldNotes);
    if (fn.isEmpty()) d.remove("fieldNotes"); else d["fieldNotes"] = fn;
    return d;
}

void RadioEditor::onSave()
{
    say(QString());
    QString err;
    const QJsonObject data = collect(&err);
    if (!err.isEmpty()) { say(err); return; }

    // A mode is running on this radio: its device binding and its "enabled"
    // are not changed under that mode. Everything else can be saved.
    if (m_radio.saved && !m_radio.file.endsWith(QLatin1String(".bt.json"))) {
        const qint64 pid = RigTools::rigDaemonOn(QStringLiteral("/dev/cat-") + QFileInfo(m_radio.file).completeBaseName());
        const bool deviceChanged = RadioStore::usbKeys(data.value("usb").toObject())
                                != RadioStore::usbKeys(m_radio.data.value("usb").toObject());
        const bool switchedOff = RadioStore::isEnabled(m_radio.data) && !RadioStore::isEnabled(data);
        const bool renamed = data.value("vendor").toString().trimmed() != m_radio.data.value("vendor").toString().trimmed()
                          || data.value("model").toString().trimmed() != m_radio.data.value("model").toString().trimmed();
        if (pid && (deviceChanged || switchedOff || renamed)) {
            say(QStringLiteral("A mode is running on this radio right now (rig daemon, process %1). Its device, its name and "
                               "its \"enabled\" switch cannot be changed under that mode: stop the mode first. "
                               "Nothing was changed.").arg(pid));
            return;
        }
    }

    // Nothing is written before the operator has SEEN what this Save changes.
    if (m_radio.saved) {
        const QStringList ch = changes();
        QMessageBox box(this);
        box.setIcon(ch.isEmpty() ? QMessageBox::Information : QMessageBox::Warning);
        box.setWindowTitle(windowTitle());
        if (ch.isEmpty()) {
            box.setText(QStringLiteral("No setting of %1 was changed.").arg(m_radio.name()));
            box.setInformativeText(QStringLiteral("Save it as it is? (This binds the radio to its device again.)"));
        } else {
            box.setText(QStringLiteral("Save %1 setting(s) changed on %2?").arg(ch.size()).arg(m_radio.name()));
            box.setInformativeText(ch.join(QStringLiteral("\n")));
        }
        QPushButton *yes = box.addButton(QStringLiteral("Save"), QMessageBox::AcceptRole);
        QPushButton *no = box.addButton(QStringLiteral("Go back"), QMessageBox::RejectRole);
        box.setDefaultButton(no);
        box.setEscapeButton(no);
        box.exec();
        if (box.clickedButton() != yes) { say(QStringLiteral("Not saved. Nothing was changed.")); return; }
    }

    RadioStore::SaveOptions opt;
    for (;;) {
        const Outcome o = m_store->save(m_radio.file, data, m_probe->presence(), opt);
        if (o.ok) { m_result = o; accept(); return; }
        if (!o.needConfirm) { say(o.message); return; }
        // The question names the radio; "No" is the default and writes nothing.
        QMessageBox box(QMessageBox::Warning, windowTitle(), o.message, QMessageBox::Yes | QMessageBox::No, this);
        box.setDefaultButton(QMessageBox::No);
        if (box.exec() != QMessageBox::Yes) { say(QStringLiteral("Nothing was changed.")); return; }
        if (o.confirmKey == QLatin1String("unbind")) opt.confirmUnbind = true;
        else                                          opt.confirmDisableOthers = true;
    }
}

void RadioEditor::onRemove()
{
    QMessageBox box(QMessageBox::Warning, windowTitle(),
                    QStringLiteral("Remove %1 from your radios?\n\nIts settings and its device binding are "
                                   "erased. No other radio is changed.").arg(m_radio.name()),
                    QMessageBox::Yes | QMessageBox::No, this);
    box.setDefaultButton(QMessageBox::No);
    if (box.exec() != QMessageBox::Yes) return;
    if (!m_radio.file.endsWith(QLatin1String(".bt.json"))) {
        const qint64 pid = RigTools::rigDaemonOn(QStringLiteral("/dev/cat-") + QFileInfo(m_radio.file).completeBaseName());
        if (pid) {
            say(QStringLiteral("A mode is running on this radio right now (rig daemon, process %1). Stop that mode first. "
                               "Nothing was removed.").arg(pid));
            return;
        }
    }
    const Outcome o = m_store->remove(m_radio.file);
    if (!o.ok) { say(o.message); return; }
    m_result = o; m_removed = true;
    accept();
}
