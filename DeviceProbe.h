#pragma once
//
// QtRadioConfig — DeviceProbe.h
// Author : Sylvain Deguire (VA2OPS)
//
// What is plugged in right now, and the moment it changes.
//
// Real time, not polling: the kernel and udev announce every device that
// appears or disappears on a socket; this listens to it and re-reads the
// device lists at once. (If that socket cannot be opened, it watches the /dev
// folder instead and says so.)  Reading the lists is a few small files - no
// program is started, nothing is opened on the devices themselves.
//
#include <QObject>
#include <QProcess>
#include "RadioStore.h"

class QSocketNotifier;
class QTimer;
class QFileSystemWatcher;

class DeviceProbe : public QObject {
    Q_OBJECT
public:
    explicit DeviceProbe(QObject *parent = nullptr);
    ~DeviceProbe() override;

    const Presence &presence() const { return m_now; }
    QString watchMode() const { return m_mode; }          // how changes are noticed
    void refreshBluetooth();                              // asks bluetoothctl, answers later

    static QList<UsbDevice> readUsbSerial();
    static QList<SoundCard> readSoundCards();

signals:
    void changed();                                       // something was plugged, unplugged or paired

private slots:
    void onKernelEvent();
    void rescan();
    void onBtFinished(int code, QProcess::ExitStatus st);

private:
    void scheduleRescan();

    Presence            m_now;
    QString             m_mode;
    int                 m_sock = -1;
    QSocketNotifier    *m_notifier = nullptr;
    QFileSystemWatcher *m_fsw = nullptr;
    QTimer             *m_coalesce = nullptr;
    QProcess           *m_bt = nullptr;
    int                 m_btStep = 0;       // 0 paired, 1 paired (older spelling), 2 connected
    QSet<QString>       m_btPairedNew;
    QMap<QString, QString> m_btNamesNew;
    bool                m_btEmptyOk = false; // the first query worked and listed nothing: "none paired" is a fact
    bool                m_btAgain = false;  // asked while a query was running: ask once more after
    QProcess           *m_btWatch = nullptr; // listens to the Bluetooth service: pairings change with no kernel event
    QTimer             *m_btCoalesce = nullptr;
};
