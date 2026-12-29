#pragma once
//
// QtRadioConfig — RadioStore.h
// Author : Sylvain Deguire (VA2OPS)
//
// The radios on disk and EVERY rule about them, in one place, with no screen
// code. The window only asks; the answers and the refusals come from here.
//
// The rules (each one learned the hard way):
//   1. A change writes ONE radio's file. Any other file it has to touch (a
//      radio switched off because it shares the interface) is listed in the
//      Outcome, so the caller can show it - and a test can prove nothing else
//      was written.
//   2. Editing keeps everything it does not understand: a radio's file is
//      changed key by key, never rebuilt from a form.
//   3. ENABLED means "has its own device, and that device is here". A radio
//      with no device, or whose device is absent, is never enabled.
//   4. One enabled radio per interface.
//   5. Taking the device away from a radio is confirmed first, with the radio
//      NAMED. Nothing is written before the answer.
//   6. A file is written whole (temporary file, then swapped in): a crash or a
//      reader in the middle never sees half a file.
//
#include <QString>
#include <QStringList>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QMap>

struct UsbDevice {
    QString node, serial, name, vidPid, portPath, byId;
    QString soundPort;                     // USB port of the sound chip that sits with this adapter (a DigiRig is both)
    QJsonObject toJson() const;
    QString label() const;                 // "CP2102N … [serial]"
};

// What is plugged in / paired right now. Gathered by DeviceProbe; a test builds
// one by hand.
struct SoundCard {
    QString portPath, name, cardId;        // the USB port tells two identical cards apart
    QJsonObject toJson() const;
};

struct Presence {
    QList<UsbDevice> usb;
    QList<SoundCard> sound;                // USB sound cards
    QSet<QString>    soundPorts;           // their USB ports
    QSet<QString>    btPaired;             // lower-case MAC addresses PAIRED with this computer
    QSet<QString>    btConnected;          // those with a live link right now (paired is NOT connected)
    QMap<QString, QString> btNames;        // lower-case MAC -> name, for the picker
    bool             btKnown = false;      // false: pairing could not be read
};

// The audio levels a radio's form shows: its own, or those of the old factory
// script it names, or the standard ones that ARE applied - never empty boxes.
struct AudioView {
    int     out = -1, in = -1, monitor = -1;   // percent; -1 = leave as it is
    QString agc;                               // "on" | "off" | "" (leave as it is)
    QString outControl = "Speaker";            // "Speaker" | "PCM"
    QString ownScript;                         // a script of the operator's own, kept
};

struct Radio {
    QString     file;                      // "yaesu-ft-897d-digirig.json"
    QJsonObject data;
    bool        saved = false;             // the operator's own (not a factory model)
    QString name() const;                  // "Yaesu FT-897D (DigiRig)"
};

struct Outcome {
    bool        ok = false;
    bool        needConfirm = false;       // ask the operator, then call again
    QString     confirmKey;                // "unbind" | "disableOthers"
    QString     message;                   // the reason, or the question
    QString     file;                      // the radio's file after the change
    QStringList written;                   // EVERY radio file this call wrote
    QStringList removed;                   // every radio file this call removed
    QStringList disabledOthers;            // names of radios switched off
    QStringList warnings;                  // the change was made, but something around it was NOT - always shown
    bool        rebind = false;            // refused: its USB device is absent, another one is plugged in
};

class RadioStore {
public:
    RadioStore(const QString &systemDir, const QString &userDir);

    QList<Radio> load() const;             // every radio file: saved ones and factory models
    // The factory models, ALL of them, always: having a radio of a model never
    // takes that model out of "Add a radio" (a second one can be added).
    QList<Radio> factoryModels() const;
    bool find(const QString &file, Radio *out) const;
    // The operator's radio files that cannot be read ("name.json: reason").
    // They are never shown as radios - and never passed over in silence.
    QStringList damaged() const;

    // ---- identity ---------------------------------------------------------
    static QSet<QString> usbKeys(const QJsonObject &usb);
    static QSet<QString> ifaceKeys(const QJsonObject &data);
    static bool hasDevice(const QJsonObject &data);
    static bool isEnabled(const QJsonObject &data);
    static bool usbPresent(const QJsonObject &usb, const QList<UsbDevice> &devs);
    static bool devicePresent(const QJsonObject &data, const Presence &p, QString *whyNot = nullptr);
    // Saved radios on the same interface. With `p`, "the same interface" is the
    // PHYSICAL one: a radio bound by a CAT adapter also holds that adapter's
    // sound chip, so a radio bound by that sound card shares its interface.
    QList<Radio> usersOf(const QJsonObject &dataWithIface, const QString &exceptFile, const Presence *p = nullptr) const;
    static QSet<QString> physicalKeys(const QJsonObject &data, const Presence *p);

    static AudioView   audioView(const QJsonObject &data);
    static QJsonObject audioLevels(const AudioView &v);     // what is stored under audio.levels

    static QString slugify(const QString &text);
    QString uniqueModel(const QString &vendor, const QString &model, const QString &originalFile) const;

    // ---- changes ----------------------------------------------------------
    struct SaveOptions { bool confirmUnbind = false; bool confirmDisableOthers = false; };
    Outcome save(const QString &originalFile, QJsonObject data, const Presence &p, const SaveOptions &o);
    Outcome setEnabled(const QString &file, bool on, const Presence &p);
    Outcome remove(const QString &file);
    // Switch off every saved+enabled radio that has no device or whose device
    // is not here. Returns their names.
    QStringList reconcile(const Presence &p, QStringList *written = nullptr);

    QString systemDir() const { return m_sys; }
    QString userDir() const   { return m_user; }

private:
    bool isSavedFile(const QString &file) const;
    bool readFile(const QString &file, QJsonObject *out) const;
    // `warn`: the file WAS written but the modes cannot see it (no link in the
    // system folder). With `warn` given that is success + a warning to show.
    bool writeRadio(const QString &file, const QJsonObject &data, QString *err, QString *warn = nullptr);
    bool writeEnabled(const QString &file, bool on, QString *err, QString *warn = nullptr);

    QString m_sys, m_user;
};
