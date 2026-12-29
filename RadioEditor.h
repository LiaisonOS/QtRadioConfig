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
