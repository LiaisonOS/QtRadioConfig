#pragma once
//
// QtRadioConfig — RigTools.h
// Author : Sylvain Deguire (VA2OPS)
//
// The tests of the radio form: Test CAT, Test PTT, Diagnostic report, Find a
// Hamlib model, Detect the VARA COM port. They work on the radio whose form
// is open - on ITS OWN device, the one picked in the USB list - never on
// "whatever radio is active". Nothing here writes a radio's settings.
//
// None of them freezes the window: each runs beside it and answers by signal.
//
// PTT safety, three layers: it releases by itself after 10 seconds; closing
// the form releases it; and the test's own rig daemon is tied to this program,
// so if the program dies the daemon dies with it and the radio un-keys.
// (A radio keyed by a CAT command does not un-key when its daemon dies: for
// PTT = RIG a guard process sends the release if this program dies.)
//
#include <QObject>
#include <QProcess>
#include <QString>
#include <QList>

class QTcpSocket;
class QTimer;

struct RigModel { QString id, label, status; };

class RigTools : public QObject {
    Q_OBJECT
public:
    struct Target {
        QString device;                 // the serial node of the picked USB device ("" = none picked)
        QString rigId, baud, ptt, conf; // as they are in the form right now
        QString vendor, model;          // for messages and the report's name
    };

    explicit RigTools(QObject *parent = nullptr);
    ~RigTools() override;

    void testCat(const Target &t);
    void diagnostic(const Target &t);
    void pttOn(const Target &t);
    void pttOff();
    bool pttIsOn() const { return m_pttOn; }
    bool busy() const { return m_job != nullptr || m_pttStarting; }
    void findModels();

    // Which Wine COM port reaches this radio (reads links only).
    static QString detectVaraCom(const QString &radioId, const QString &device, QString *recommended);
    // Process number of a rig daemon that holds this serial device (a mode is using the radio), or 0.
    static qint64 rigDaemonOn(const QString &device);

signals:
    void catResult(bool ok, const QString &message);
    void diagResult(bool ok, const QString &message);
    void pttChanged(bool on, bool ok, const QString &message);
    void modelsReady(const QList<RigModel> &models, const QString &error);
    void busyChanged();

private:
    QString checkTarget(const Target &t, bool needFree) const;
    void run(const QStringList &args, int timeoutMs, std::function<void(bool timedOut, int code, const QString &out, const QString &err)> done);
    void pttTeardown(bool tell, bool ok, const QString &message);
    static QStringList lineArgs(const Target &t);          // the PTT method and extra settings, for every rigctl / rigctld
    bool unkeyDirect();                                    // last resort: one "T 0" straight on the radio's device
    void pttTryConnect();

    QProcess   *m_job = nullptr;
    QTimer     *m_jobTimer = nullptr;

    QProcess   *m_pttProc = nullptr;
    QProcess   *m_pttGuardProc = nullptr; // un-keys a CAT-keyed radio if THIS program dies (see pttOn)
    QTcpSocket *m_pttSock = nullptr;
    QTimer     *m_pttGuard = nullptr;     // releases after 10 s
    QTimer     *m_pttRetry = nullptr;     // waits for the test daemon's port to open
    int         m_pttPort = 0, m_pttTries = 0, m_pttStep = 0;
    bool        m_pttOn = false, m_pttStarting = false;
    QString     m_pttName;
    Target      m_pttTarget;
};
