//
// QtRadioConfig — RigBind.cpp
// Author : Sylvain Deguire (VA2OPS)
//
#include "RigBind.h"

void RigBind::apply()
{
    if (m_proc) { m_again = true; return; }
    m_proc = new QProcess(this);
    auto end = [this](bool ok, const QString &msg) {
        QProcess *p = m_proc; m_proc = nullptr; if (p) p->deleteLater();
        emit finished(ok, msg);
        if (m_again) { m_again = false; apply(); }
    };
    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, end](int code, QProcess::ExitStatus st) {
        if (!m_proc) return;
        const QString err = QString::fromLocal8Bit(m_proc->readAllStandardError() + m_proc->readAllStandardOutput()).trimmed();
        if (st == QProcess::NormalExit && code == 0) {
            // The tool says "skip <radio>: no serial…" for an adapter it cannot
            // name - and still exits 0. That radio will never get its CAT name:
            // it is a problem, and it is reported.
            QStringList skipped;
            for (const QString &ln : err.split('\n')) if (ln.trimmed().startsWith("skip ")) skipped << ln.trimmed().mid(5);
            m_skipped = skipped.join("; ");
            // The tool re-triggers udev and returns at once: USB names may blink
            // for a moment. Wait for udev to be done before anything looks at them.
            QProcess *done = m_proc; m_proc = new QProcess(this); done->deleteLater();
            auto settled = [this, end](int, QProcess::ExitStatus) {
                if (m_skipped.isEmpty()) end(true, QString());
                else end(false, QStringLiteral("This radio's adapter cannot be given its own CAT name, so no mode will be able "
                                               "to open it: %1. (An adapter with no serial number - some CH340 cables - "
                                               "cannot be told apart from another one.)").arg(m_skipped));
            };
            connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, settled);
            connect(m_proc, &QProcess::errorOccurred, this, [settled](QProcess::ProcessError e) {
                if (e == QProcess::FailedToStart) settled(0, QProcess::NormalExit); });
            m_proc->start("udevadm", {"settle", "--timeout=5"});
        }
        else end(false, QStringLiteral("The radio's CAT name could not be rebuilt (li-rig-bind ended with code %1). "
                                       "The radio file IS saved, but a mode may not find the radio until this works. %2")
                            .arg(code).arg(err.left(300)));
    });
    connect(m_proc, &QProcess::errorOccurred, this, [this, end](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart || !m_proc) return;
        end(false, QStringLiteral("The radio file IS saved, but the binding tool could not be started "
                                  "(sudo or /opt/liaisonos/bin/li-rig-bind.py missing): a mode may not find the radio."));
    });
    m_proc->start("sudo", {"-n", "/opt/liaisonos/bin/li-rig-bind.py", "--apply"});
}
