//
// QtRadioConfig — RigTools.cpp
// Author : Sylvain Deguire (VA2OPS)
//
#include "RigTools.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <csignal>
#include <sys/prctl.h>

static const char *RIGCTLD = "/usr/local/bin/rigctld";

RigTools::RigTools(QObject *parent) : QObject(parent)
{
    m_pttGuard = new QTimer(this); m_pttGuard->setSingleShot(true); m_pttGuard->setInterval(10000);
    connect(m_pttGuard, &QTimer::timeout, this, [this] {
        pttTeardown(true, true, QStringLiteral("PTT released by itself after 10 seconds."));
    });
    m_pttRetry = new QTimer(this); m_pttRetry->setSingleShot(true); m_pttRetry->setInterval(100);
    connect(m_pttRetry, &QTimer::timeout, this, &RigTools::pttTryConnect);
}

RigTools::~RigTools()
{
    pttTeardown(false, true, QString());
    if (m_job) { m_job->disconnect(this); m_job->kill(); m_job->waitForFinished(500); }
}

qint64 RigTools::rigDaemonOn(const QString &device)
{
    // Read from /proc only - opens nothing.
    const QString real = QFileInfo(device).canonicalFilePath();
    if (real.isEmpty()) return 0;
    for (const QString &pid : QDir("/proc").entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool num = false; const qint64 n = pid.toLongLong(&num);
        if (!num) continue;
        QFile f("/proc/" + pid + "/cmdline");
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QList<QByteArray> args = f.readAll().split('\0');
        if (args.isEmpty() || !QFileInfo(QString::fromLocal8Bit(args[0])).fileName().contains("rigctld")) continue;
        for (int i = 1; i < args.size(); ++i) {
            const QString a = QString::fromLocal8Bit(args[i]);
            if (a.startsWith("/dev/") && QFileInfo(a).canonicalFilePath() == real) return n;
        }
    }
    return 0;
}

// The PTT method and the extra Hamlib settings go on EVERY rigctl / rigctld
// started here. Without them Hamlib opens the serial port with its control
// lines raised: on an interface that keys the radio with RTS or DTR (a
// DigiRig), a mere "read the frequency" would put the radio on the air.
QStringList RigTools::lineArgs(const Target &t)
{
    QStringList a;
    if (!t.ptt.isEmpty()) a << "-P" << t.ptt;
    if (!t.conf.trimmed().isEmpty()) a << "--set-conf=" + t.conf.trimmed();
    return a;
}

QString RigTools::checkTarget(const Target &t, bool needFree) const
{
    if (t.device.isEmpty()) return QStringLiteral("Select this radio's USB device first, then test.");
    if (!QFileInfo::exists(t.device)) return QStringLiteral("The selected USB device is not present now — plug the radio's interface in.");
    if (t.rigId.trimmed().isEmpty()) return QStringLiteral("Set the Hamlib rig ID first.");
    if (needFree) {
        const qint64 pid = rigDaemonOn(t.device);
        if (pid) return QStringLiteral("A rig daemon is already using this radio's device (process %1) - normally a mode "
                                       "running on it. Stop that mode, then test. Nothing was done.").arg(pid);
    }
    return QString();
}

void RigTools::run(const QStringList &args, int timeoutMs,
                   std::function<void(bool, int, const QString &, const QString &)> done)
{
    m_job = new QProcess(this);
    m_jobTimer = new QTimer(m_job); m_jobTimer->setSingleShot(true);
    auto finish = [this, done](bool timedOut, int code) {
        QProcess *p = m_job; if (!p) return;
        m_job = nullptr;
        const QString out = QString::fromLocal8Bit(p->readAllStandardOutput());
        const QString err = QString::fromLocal8Bit(p->readAllStandardError());
        p->disconnect(this); p->deleteLater();
        emit busyChanged();
        done(timedOut, code, out, err);
    };
    connect(m_job, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [finish](int code, QProcess::ExitStatus) { finish(false, code); });
    connect(m_job, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) finish(false, -2); });
    connect(m_jobTimer, &QTimer::timeout, this, [this, finish] {
        if (!m_job) return;
        m_job->blockSignals(true); m_job->kill(); m_job->waitForFinished(1000); m_job->blockSignals(false);
        finish(true, -1);
    });
    m_job->start(args.first(), args.mid(1));
    m_jobTimer->start(timeoutMs);
    emit busyChanged();
}

// ---------------------------------------------------------------------------
// Test CAT: open the radio's own device, read the frequency once, close.
// ---------------------------------------------------------------------------
void RigTools::testCat(const Target &t)
{
    if (busy()) return;
    const QString why = checkTarget(t, true);
    if (!why.isEmpty()) { emit catResult(false, why); return; }
    QStringList cmd{"rigctl", "-m", t.rigId.trimmed(), "-r", t.device};
    if (!t.baud.isEmpty()) cmd << "-s" << t.baud;
    cmd << lineArgs(t) << "f";
    const QString dev = t.device;
    run(cmd, 6000, [this, dev](bool timedOut, int code, const QString &out, const QString &err) {
        if (code == -2) { emit catResult(false, QStringLiteral("The program \"rigctl\" (Hamlib) could not be started on this computer.")); return; }
        if (timedOut)   { emit catResult(false, QStringLiteral("No answer: the CAT query timed out on %1. Check the rig ID, the baud rate and the cable.").arg(dev)); return; }
        static const QRegularExpression num("^\\d{3,}$");
        for (const QString &ln : out.split('\n'))
            if (num.match(ln.trimmed()).hasMatch()) {
                emit catResult(true, QStringLiteral("CAT OK on %1 — %2 MHz.").arg(dev).arg(ln.trimmed().toDouble() / 1e6, 0, 'f', 6));
                return;
            }
        emit catResult(false, QStringLiteral("Opened %1 but got no frequency — check the rig ID / baud rate / cable. %2")
                                  .arg(dev, (out + err).simplified().left(200)));
    });
}

// ---------------------------------------------------------------------------
// Diagnostic report: the same query at full Hamlib debug, saved in Documents.
// ---------------------------------------------------------------------------
void RigTools::diagnostic(const Target &t)
{
    if (busy()) return;
    const QString why = checkTarget(t, true);
    if (!why.isEmpty()) { emit diagResult(false, why); return; }
    QStringList cmd{"rigctl", "-m", t.rigId.trimmed(), "-r", t.device};
    if (!t.baud.isEmpty()) cmd << "-s" << t.baud;
    cmd << lineArgs(t) << "-vvvvv" << "f";
    const Target tt = t;
    run(cmd, 12000, [this, tt, cmd](bool timedOut, int code, const QString &out, const QString &err) {
        QString verdict; bool ok = false;
        if (code == -2)      verdict = QStringLiteral("COULD NOT RUN the test: the program \"rigctl\" (Hamlib) could not be started.");
        else if (timedOut)   verdict = QStringLiteral("TIMEOUT - the radio did not answer within 12 seconds.");
        else {
            static const QRegularExpression num("^\\d{3,}$");
            double hz = 0;
            for (const QString &ln : out.split('\n')) if (num.match(ln.trimmed()).hasMatch()) hz = ln.trimmed().toDouble();
            if (hz > 0) { ok = true; verdict = QStringLiteral("CAT OK - the radio answered: %1 MHz").arg(hz / 1e6, 0, 'f', 6); }
            else verdict = QStringLiteral("NO ANSWER - the device opened but no frequency came back (exit code %1). Check Rig ID / baud / cable.").arg(code);
        }
        QStringList byId;
        const QDir d("/dev/serial/by-id");
        for (const QString &n : d.entryList(QDir::Files | QDir::System | QDir::NoDotAndDotDot))
            if (QFileInfo(d.filePath(n)).canonicalFilePath() == QFileInfo(tt.device).canonicalFilePath()) byId << n;
        QString slug = (tt.vendor + "-" + tt.model).toLower();
        slug.replace(QRegularExpression("[^a-z0-9]+"), "-");
        while (slug.startsWith('-')) slug.remove(0, 1);
        while (slug.endsWith('-')) slug.chop(1);
        if (slug.isEmpty()) slug = "radio";
        const QDateTime now = QDateTime::currentDateTime();
        const QString path = QDir::homePath() + "/Documents/li-cat-diag-" + slug + "-" + now.toString("yyyyMMdd-HHmmss") + ".txt";
        const QStringList rep{
            "=== LiaisonOS - CAT diagnostic report ===",
            "Date    : " + now.toString("yyyy-MM-dd HH:mm:ss t"),
            "Radio   : " + tt.vendor + " " + tt.model,
            QString("Hamlib  : id=%1 baud=%2 ptt=%3 conf=%4").arg(tt.rigId, tt.baud.isEmpty() ? "(default)" : tt.baud,
                                                                  tt.ptt.isEmpty() ? "(default)" : tt.ptt,
                                                                  tt.conf.trimmed().isEmpty() ? "(none)" : tt.conf.trimmed()),
            "Device  : " + tt.device,
            "USB name: " + (byId.isEmpty() ? QString("(no by-id name)") : byId.join(", ")),
            "Command : " + cmd.join(' '),
            "",
            "RESULT  : " + verdict,
            "",
            "--- full Hamlib conversation ---",
            (out + err).trimmed().isEmpty() ? QString("(no output)") : (out + err).trimmed(),
            ""};
        QDir().mkpath(QDir::homePath() + "/Documents");
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(rep.join('\n').toUtf8()) < 0) {
            emit diagResult(false, verdict + QStringLiteral("  BUT the report could not be saved: ") + f.errorString());
            return;
        }
        f.close();
        emit diagResult(ok, verdict + QStringLiteral("  Report saved: ") + QString(path).replace(QDir::homePath(), "~"));
    });
}

// ---------------------------------------------------------------------------
// Test PTT: a short-lived rig daemon on the radio's own device, keyed for at
// most 10 seconds.
// ---------------------------------------------------------------------------
void RigTools::pttOn(const Target &t)
{
    if (busy() || m_pttOn) return;
    const QString why = checkTarget(t, true);
    if (!why.isEmpty()) { emit pttChanged(false, false, why); return; }
    m_pttName = (t.vendor + " " + t.model).trimmed();
    m_pttTarget = t;
    if (m_pttTarget.ptt.isEmpty()) m_pttTarget.ptt = QStringLiteral("RIG");

    QTcpServer probe;                                        // a free port on this computer
    if (!probe.listen(QHostAddress::LocalHost, 0)) { emit pttChanged(false, false, QStringLiteral("No free network port for the test.")); return; }
    m_pttPort = probe.serverPort();
    probe.close();

    // -T 127.0.0.1: the test daemon answers this computer only, never the network.
    QStringList args{"-m", t.rigId.trimmed(), "-r", t.device, "-T", "127.0.0.1", "-t", QString::number(m_pttPort)};
    args << lineArgs(m_pttTarget);
    if (!t.baud.isEmpty()) args << "-s" << t.baud;
    m_pttProc = new QProcess(this);
    // If this program dies, the test daemon dies with it: the radio cannot stay keyed.
    m_pttProc->setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGKILL); });
    connect(m_pttProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [this](int, QProcess::ExitStatus) {
        if (!m_pttProc) return;                              // our own teardown
        pttTeardown(true, false, m_pttOn
            ? QStringLiteral("The test's rig daemon stopped by itself.")
            : QStringLiteral("The rig daemon did not stay up on this device — it may be in use, or the rig ID / PTT method is wrong."));
    });
    connect(m_pttProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart && m_pttProc)
            pttTeardown(true, false, QStringLiteral("Could not start %1 on this computer.").arg(RIGCTLD));
    });
    m_pttStarting = true; m_pttTries = 0; m_pttStep = 0;
    emit busyChanged();
    m_pttProc->start(RIGCTLD, args);

    // A radio keyed by a CAT command (PTT = RIG) does NOT un-key when its rig
    // daemon is killed. If this program dies during the test, nothing would be
    // left to send the release. So a small guard waits beside it: it reads a
    // pipe held by this program. "ok" on the pipe = normal end, the guard
    // leaves. The pipe closing with no "ok" = this program died: the guard
    // waits for the test daemon to let go of the device, then sends one
    // "T 0" straight on the radio's device.
    if (m_pttTarget.ptt == QLatin1String("RIG") && m_pttProc->waitForStarted(2000)) {
        QStringList unkey{"rigctl", "-m", t.rigId.trimmed(), "-r", t.device};
        if (!t.baud.isEmpty()) unkey << "-s" << t.baud;
        unkey << lineArgs(m_pttTarget) << "T" << "0";
        static const char *script =
            "rp=$1; shift; IFS= read -r x; [ \"$x\" = ok ] && exit 0; "
            "n=0; while kill -0 \"$rp\" 2>/dev/null && [ $n -lt 40 ]; do sleep 0.1; n=$((n+1)); done; "
            "exec \"$@\"";
        m_pttGuardProc = new QProcess(this);
        m_pttGuardProc->setProcessChannelMode(QProcess::ForwardedChannels);
        m_pttGuardProc->setInputChannelMode(QProcess::ManagedInputChannel);
        m_pttGuardProc->start("/bin/sh", QStringList{"-c", QString::fromLatin1(script), "li-ptt-guard",
                                                     QString::number(m_pttProc->processId())} + unkey);
    }
    m_pttRetry->start();
}

void RigTools::pttTryConnect()
{
    if (!m_pttProc) return;
    // The rig daemon talks to the radio BEFORE it opens its port: a radio that
    // is switched off or slow makes it wait. It is given 20 seconds while it is
    // alive (a daemon that died is reported at once, by its own signal). No
    // other rig daemon holds the device - that was checked before starting.
    if (++m_pttTries > 200) {
        pttTeardown(true, false, QStringLiteral("The radio did not answer within 20 seconds, so nothing was keyed. Check that the "
                                                "radio is switched on, and its rig ID and baud rate."));
        return;
    }
    if (m_pttSock) { m_pttSock->disconnect(this); m_pttSock->deleteLater(); }
    m_pttSock = new QTcpSocket(this);
    connect(m_pttSock, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        if (m_pttStep == 0 && m_pttProc) { m_pttRetry->start(); return; }   // port not open yet: look again
        // The link to the test daemon broke AFTER the key command may have gone:
        // never wait and hope - un-key and stop.
        if (m_pttProc) pttTeardown(true, false, QStringLiteral("The link to the test daemon was lost: PTT was released."));
    });
    connect(m_pttSock, &QTcpSocket::connected, this, [this] {
        m_pttStep = 1;
        // The 10-second release starts NOW, with the key command - not when the
        // radio confirms. A lost answer must never leave the radio keyed.
        m_pttGuard->start();
        m_pttSock->write("T 1\n");                           // key
    });
    connect(m_pttSock, &QTcpSocket::readyRead, this, [this] {
        const QByteArray in = m_pttSock->readAll();
        if (m_pttStep == 1) {                                // answer to "T 1": now read it back
            if (!in.contains("RPRT 0")) {
                pttTeardown(true, false, QStringLiteral("The radio refused the PTT command (%1) — check the PTT method.").arg(QString::fromLatin1(in.simplified())));
                return;
            }
            m_pttStep = 2;
            m_pttSock->write("t\n");
        } else if (m_pttStep == 2) {
            if (!in.trimmed().startsWith('1')) {
                pttTeardown(true, false, QStringLiteral("The command was accepted but PTT did not engage — check the PTT method."));
                return;
            }
            m_pttStep = 3; m_pttOn = true; m_pttStarting = false;
            emit busyChanged();
            emit pttChanged(true, true, QStringLiteral("PTT ON — %1 is TRANSMITTING. It releases by itself after 10 seconds.").arg(m_pttName));
        }
    });
    m_pttSock->connectToHost(QHostAddress::LocalHost, quint16(m_pttPort));
}

void RigTools::pttOff()
{
    if (!m_pttProc) return;
    pttTeardown(true, true, QStringLiteral("PTT released."));
}

bool RigTools::unkeyDirect()
{
    // One "T 0" straight on the radio's own device. Needed when the radio is
    // keyed by a CAT command (PTT = RIG): stopping the daemon then does NOT
    // un-key it - only this command does.
    const Target &t = m_pttTarget;
    if (t.device.isEmpty() || t.rigId.trimmed().isEmpty()) return false;
    QStringList cmd{"-m", t.rigId.trimmed(), "-r", t.device};
    if (!t.baud.isEmpty()) cmd << "-s" << t.baud;
    cmd << lineArgs(t) << "T" << "0";
    QProcess p;
    p.start("rigctl", cmd);
    if (!p.waitForFinished(4000)) { p.kill(); p.waitForFinished(500); return false; }
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

void RigTools::pttTeardown(bool tell, bool ok, const QString &message)
{
    const bool had = m_pttProc != nullptr;
    const bool keyedMaybe = m_pttStep >= 1;                  // the key command may have reached the radio
    bool unkeyed = false;
    m_pttGuard->stop(); m_pttRetry->stop();
    if (m_pttSock) {
        if (m_pttSock->state() == QAbstractSocket::ConnectedState) {
            m_pttSock->readAll();
            m_pttSock->write("T 0\n");                       // un-key
            if (m_pttSock->waitForBytesWritten(500) && m_pttSock->waitForReadyRead(1500))
                unkeyed = m_pttSock->readAll().contains("RPRT 0");
        }
        m_pttSock->disconnect(this); m_pttSock->deleteLater(); m_pttSock = nullptr;
    }
    if (m_pttProc) {
        QProcess *p = m_pttProc; m_pttProc = nullptr;        // stopping the daemon drops PTT for good
        p->disconnect(this);
        p->terminate();
        if (!p->waitForFinished(1500)) { p->kill(); p->waitForFinished(500); }
        p->deleteLater();
    }
    // RTS / DTR keying drops when the daemon closes the port. CAT keying does
    // not: if the un-key was not confirmed, send it once more on the device,
    // and SAY SO if even that failed - never claim a release that is not sure.
    QString text = message; bool good = ok;
    if (had && keyedMaybe && !unkeyed && m_pttTarget.ptt == QLatin1String("RIG")) {
        if (!unkeyDirect()) {
            good = false;
            text += QStringLiteral("  WARNING: the radio did not confirm the release. LOOK AT THE RADIO — if it is still "
                                   "transmitting, un-key it by hand (PTT / power) now.");
        }
    }
    // The release is done (or said to have failed): the guard is told this was
    // a normal end, LAST, so it stays on watch until this very point.
    if (m_pttGuardProc) {
        QProcess *g = m_pttGuardProc; m_pttGuardProc = nullptr;
        g->write("ok\n");
        g->waitForBytesWritten(500);
        g->closeWriteChannel();
        if (!g->waitForFinished(1500)) { g->kill(); g->waitForFinished(500); }
        g->deleteLater();
    }
    m_pttOn = false; m_pttStarting = false; m_pttStep = 0;
    if (had) emit busyChanged();
    if (tell && had) emit pttChanged(false, good, text);
}

// ---------------------------------------------------------------------------
// Find a Hamlib model
// ---------------------------------------------------------------------------
void RigTools::findModels()
{
    if (busy()) return;
    run({"rigctl", "-l"}, 10000, [this](bool timedOut, int code, const QString &out, const QString &) {
        if (code == -2 || timedOut) { emit modelsReady({}, QStringLiteral("Hamlib's list of radios could not be read (rigctl) on this computer.")); return; }
        static const QRegularExpression row("^\\s*(\\d+)\\s+(.*\\S)\\s*$");
        static const QRegularExpression ver("^\\d{6,}");
        static const QStringList statuses{"Alpha", "Untested", "Beta", "Stable", "Unstable", "Bench"};
        QList<RigModel> models;
        for (const QString &ln : out.split('\n')) {
            const QRegularExpressionMatch m = row.match(ln);
            if (!m.hasMatch()) continue;
            QStringList toks = m.captured(2).split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
            if (!toks.isEmpty() && toks.last().startsWith("RIG_MODEL_")) toks.removeLast();
            QString status;
            if (!toks.isEmpty() && statuses.contains(toks.last())) status = toks.takeLast();
            if (!toks.isEmpty() && ver.match(toks.last()).hasMatch()) toks.removeLast();
            RigModel r; r.id = m.captured(1); r.status = status; r.label = toks.join(' ');
            if (!r.label.isEmpty()) models.append(r);
        }
        emit modelsReady(models, models.isEmpty() ? QStringLiteral("Hamlib returned no radio model.") : QString());
    });
}

// ---------------------------------------------------------------------------
// Detect the VARA COM port
// ---------------------------------------------------------------------------
QString RigTools::detectVaraCom(const QString &radioId, const QString &device, QString *recommended)
{
    // VARA FM reaches the radio through ~/.wine32/dosdevices/comN links. The
    // one that points at THIS radio's own name (/dev/cat-<id>) is the port.
    auto rec = [recommended](const QString &c) { if (recommended) *recommended = c; };
    QString target = radioId.isEmpty() ? QString() : "/dev/cat-" + radioId;
    if ((target.isEmpty() || !QFileInfo::exists(target)) && !device.isEmpty() && QFileInfo::exists(device))
        target = QFileInfo(device).canonicalFilePath();
    if (target.isEmpty()) {
        rec("COM10");
        return QStringLiteral("Pick this radio's USB device above first. COM10 is the LiaisonOS standard - "
                              "it is pointed at this radio each time VARA FM starts on it.");
    }
    const QDir dos(QDir::homePath() + "/.wine32/dosdevices");
    if (!dos.exists()) { rec(QString()); return QStringLiteral("Wine prefix not found — VARA FM is not installed on this computer."); }
    const QString real = QFileInfo(target).canonicalFilePath();
    static const QRegularExpression com("^com\\d+$", QRegularExpression::CaseInsensitiveOption);
    QStringList names = dos.entryList(QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &n : names) {
        if (!com.match(n).hasMatch()) continue;
        const QFileInfo fi(dos.filePath(n));
        if (!fi.isSymLink()) continue;
        if (fi.symLinkTarget() == target || (!real.isEmpty() && fi.canonicalFilePath() == real)) {
            rec(n.toUpper());
            return QFileInfo::exists(target)
                ? QStringLiteral("%1 reaches this radio (%1 -> %2). Use %1.").arg(n.toUpper(), target)
                : QStringLiteral("%1 is mapped to this radio (%2), but the radio is not connected right now — plug it in to confirm.").arg(n.toUpper(), target);
        }
    }
    rec("COM10");
    return QStringLiteral("No COM port is mapped to this radio yet. COM10 is the LiaisonOS standard — set it and "
                          "LiaisonOS will link it to this radio on the next VARA FM start.");
}
