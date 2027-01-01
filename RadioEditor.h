#pragma once
//
// QtRadioConfig — RadioEditor.h
// Author : Sylvain Deguire (VA2OPS)
// The form for ONE radio - every setting the classic Radio Configuration has.
// Its heading always says which radio it is. It changes only the fields it
// shows; anything else in the radio's file is kept as it is.
//
#include <QDialog>
#include "RadioStore.h"
#include "RigTools.h"

class DeviceProbe;
class QLineEdit;
class QCheckBox;
class QComboBox;
class QSpinBox;
class QPlainTextEdit;
class QLabel;
class QFrame;
class QGroupBox;
class QPushButton;

class RadioEditor : public QDialog {
    Q_OBJECT
public:
    RadioEditor(RadioStore *store, DeviceProbe *probe, const Radio &radio,
                bool highlightDevice, QWidget *parent = nullptr);

    Outcome result() const { return m_result; }      // what Save / Remove did
    bool    removed() const { return m_removed; }

public slots:
    void devicesChanged();                           // plug / unplug / pairing while the form is open
    void done(int r) override;                       // leaving the form always releases PTT

private slots:
    void onSave();
    void onRemove();

private:
    void fillUsb();
    void fillSound();
    void fillBluetooth();
    void syncInterface();
    QString selectedNode() const;                    // serial node of the USB device picked in the list
    RigTools::Target target() const;                 // this radio, as the form shows it now
    void showResult(QLabel *where, bool ok, const QString &text);
    void syncToolButtons();
    void pickModel(const QList<RigModel> &models);
    QJsonObject collect(QString *err) const;
    void say(const QString &text);

    // Every setting of the form is watched against what it was when the form
    // opened: a changed one is framed in orange at once, and Save lists every
    // change (old -> new) and asks before anything is written. Added after a
    // baud rate changed by the mouse wheel was saved unseen (2026-12-29).
    struct Tracked { QWidget *w; QString label; QString base; QString baseShown; QGroupBox *section; };
    void track(QWidget *w, const QString &label, QGroupBox *section = nullptr);
    static QString valueOf(const QWidget *w);    // what is compared (a list: its stored value, not its wording)
    static QString shownOf(const QWidget *w);    // what the operator reads
    void markChanges();
    QStringList changes() const;             // "Label: old -> new", only what Save would write differently
    QList<Tracked> m_tracked;

    RadioStore  *m_store;
    DeviceProbe *m_probe;
    Radio        m_radio;
    Outcome      m_result;
    bool         m_removed = false;

    // radio
    QLineEdit *m_vendor, *m_model;
    QCheckBox *m_hf, *m_vhf, *m_uhf, *m_enabled;
    // interface
    QComboBox *m_usb, *m_sound, *m_kissBaud;
    QCheckBox *m_kiss;
    QLabel    *m_usbNote, *m_soundNote;
    QFrame    *m_usbBox;
    // CAT
    QGroupBox *m_catBox;
    QLineEdit *m_rigId, *m_rigConf;
    QComboBox *m_baud, *m_ptt;
    QCheckBox *m_pttOnly, *m_primeRig;
    // VARA FM
    QGroupBox *m_varaBox;
    QLineEdit *m_varaRig, *m_varaPort, *m_varaBaud;
    QComboBox *m_varaVia, *m_varaDtr, *m_varaRts;
    // Bluetooth
    QGroupBox *m_btBox;
    QLineEdit *m_btName;
    QComboBox *m_btDevice, *m_btChannel;
    QLabel    *m_btNote;
    // The obvious device is selected for the operator - and only the obvious
    // one: a radio that has no device yet, and exactly ONE candidate. Two
    // candidates, or a list the operator has touched: nothing is selected.
    bool m_autoReady = false;                    // the form is built and watched
    bool m_usbTouched = false, m_usbAuto = false;
    bool m_btTouched = false,  m_btAuto = false;
    bool m_enabledTouched = false, m_enabledAuto = false;   // "Radio enabled" ticked with a device selected here
    // audio levels
    QGroupBox *m_audioBox;
    QSpinBox  *m_audOut, *m_audIn, *m_audMon;
    QComboBox *m_audAgc, *m_audCtl;
    QLabel    *m_audOwn;
    // notes
    QPlainTextEdit *m_notes, *m_fieldNotes;
    QLabel *m_error;
    // tests
    RigTools    *m_tools;
    QPushButton *m_testCat, *m_testPtt, *m_diag, *m_find, *m_detect;
    QLabel      *m_catResult, *m_varaResult;
};
