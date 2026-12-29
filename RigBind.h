#pragma once
//
// QtRadioConfig — RigBind.h
// Author : Sylvain Deguire (VA2OPS)
// After any change to a radio, the per-radio CAT names (/dev/cat-<radio>) are
// rebuilt from the bindings by /opt/liaisonos/bin/li-rig-bind.py. It runs
// beside the window (never blocks it) and a failure is reported, not hidden.
//
#include <QObject>
#include <QProcess>

class RigBind : public QObject {
    Q_OBJECT
public:
    explicit RigBind(QObject *parent = nullptr) : QObject(parent) {}
    void apply();                       // asked again while running: runs once more after
    bool busy() const { return m_proc != nullptr; }
signals:
    void finished(bool ok, const QString &message);
private:
    QProcess *m_proc = nullptr;
    bool      m_again = false;
    QString   m_skipped;          // radios the tool could not bind (said, not hidden)
};
