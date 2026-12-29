//
// QtRadioConfig — DeviceProbe.cpp
// Author : Sylvain Deguire (VA2OPS)
//
#include "DeviceProbe.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QRegularExpression>
#include <QSocketNotifier>
#include <QTimer>
#include <sys/socket.h>
#include <linux/netlink.h>
#include <unistd.h>
#include <cstring>

static QString readSmall(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    return QString::fromUtf8(f.readAll()).trimmed();
}

QList<UsbDevice> DeviceProbe::readUsbSerial()
{
    QList<UsbDevice> out;
    QHash<QString, QString> pathByNode;
    const QDir byPath("/dev/serial/by-path");
    for (const QString &n : byPath.entryList(QDir::Files | QDir::System | QDir::NoDotAndDotDot))
        pathByNode.insert(QFileInfo(byPath.filePath(n)).canonicalFilePath(), n);

    QSet<QString> seen;
    const QDir byId("/dev/serial/by-id");
    for (const QString &n : byId.entryList(QDir::Files | QDir::System | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString node = QFileInfo(byId.filePath(n)).canonicalFilePath();
        if (node.isEmpty() || seen.contains(node)) continue;
        seen.insert(node);
        UsbDevice d; d.node = node; d.byId = n; d.portPath = pathByNode.value(node);
        // walk up /sys from the tty to the USB device that carries idVendor
        QString cur = QFileInfo("/sys/class/tty/" + QFileInfo(node).fileName() + "/device").canonicalFilePath();
        for (int i = 0; i < 7 && !cur.isEmpty(); ++i) {
            if (QFileInfo::exists(cur + "/idVendor")) {
                d.serial = readSmall(cur + "/serial");
                const QString vid = readSmall(cur + "/idVendor"), pid = readSmall(cur + "/idProduct");
                if (!vid.isEmpty()) d.vidPid = vid + ":" + pid;
                d.name = readSmall(cur + "/product");
                if (d.name.isEmpty()) d.name = readSmall(cur + "/manufacturer");
                break;
            }
            const QString parent = QFileInfo(cur).path();
            if (parent == cur) break;
            cur = parent;
        }
        if (d.name.isEmpty()) d.name = n;
        // The sound chip that sits with this adapter: in the same USB device, or
        // its neighbour under the same small hub (a DigiRig). Its USB port is
        // written the way the sound system names it: usb-<controller>-<port>.
        if (!cur.isEmpty() && QFileInfo::exists(cur + "/idVendor")) {
            auto hasSound = [](const QString &dev) {
                for (const QString &sub : QDir(dev).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
                    if (QFileInfo::exists(dev + "/" + sub + "/sound")) return true;
                return false;
            };
            QString snd = hasSound(cur) ? cur : QString();
            if (snd.isEmpty()) {
                const QString hub = QFileInfo(cur).path();
                for (const QString &sib : QDir(hub).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                    const QString c = hub + "/" + sib;
                    if (c != cur && QFileInfo::exists(c + "/idVendor") && hasSound(c)) { snd = c; break; }
                }
            }
            if (!snd.isEmpty()) {
                static const QRegularExpression root("^usb\\d+$");
                QString up = snd, controller;
                for (int i = 0; i < 10 && up != "/"; ++i) {
                    if (root.match(QFileInfo(up).fileName()).hasMatch()) { controller = QFileInfo(QFileInfo(up).path()).fileName(); break; }
                    up = QFileInfo(up).path();
                }
                const QString devpath = readSmall(snd + "/devpath");
                if (!controller.isEmpty() && !devpath.isEmpty()) d.soundPort = "usb-" + controller + "-" + devpath;
            }
        }
        out.append(d);
    }
    return out;
}

QList<SoundCard> DeviceProbe::readSoundCards()
{
    // /proc/asound/cards:  " 1 [Device ]: USB-Audio - USB PnP Sound Device"
    //                      "              C-Media … at usb-0000:00:14.0-1.2, full speed"
    QList<SoundCard> out;
    QFile f("/proc/asound/cards");
    if (!f.open(QIODevice::ReadOnly)) return out;
    static const QRegularExpression head("^\\s*\\d+\\s+\\[([^\\]]*)\\]:\\s*(\\S+)\\s+-\\s+(.*)$");
    static const QRegularExpression at("\\bat\\s+(usb-[^,\\s]+)");
    SoundCard cur; QString driver;
    for (const QString &ln : QString::fromUtf8(f.readAll()).split('\n')) {
        const QRegularExpressionMatch h = head.match(ln);
        if (h.hasMatch()) { cur = SoundCard(); cur.cardId = h.captured(1).trimmed(); driver = h.captured(2); cur.name = h.captured(3).trimmed(); continue; }
        if (!driver.isEmpty()) {
            const QRegularExpressionMatch a = at.match(ln);
            if (a.hasMatch() && driver == "USB-Audio") { cur.portPath = a.captured(1); out.append(cur); }
            driver.clear();
        }
    }
    return out;
}

static QSet<QString> portsOf(const QList<SoundCard> &cards)
{
    QSet<QString> p; for (const SoundCard &c : cards) p.insert(c.portPath); return p;
}

DeviceProbe::DeviceProbe(QObject *parent) : QObject(parent)
{
    m_coalesce = new QTimer(this);
    m_coalesce->setSingleShot(true);
    m_coalesce->setInterval(40);            // one plug = a burst of events: read once
    connect(m_coalesce, &QTimer::timeout, this, &DeviceProbe::rescan);

    // The kernel (group 1) and udev (group 2, sent once the /dev names exist)
    // announce every device change here. No privilege is needed to listen.
    m_sock = ::socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_KOBJECT_UEVENT);
    if (m_sock >= 0) {
        sockaddr_nl a; std::memset(&a, 0, sizeof a);
        a.nl_family = AF_NETLINK; a.nl_groups = 1 | 2;
        if (::bind(m_sock, reinterpret_cast<sockaddr *>(&a), sizeof a) == 0) {
            m_notifier = new QSocketNotifier(m_sock, QSocketNotifier::Read, this);
            connect(m_notifier, &QSocketNotifier::activated, this, &DeviceProbe::onKernelEvent);
            m_mode = QStringLiteral("live (kernel device events)");
        } else {
            ::close(m_sock); m_sock = -1;
        }
    }
    if (m_sock < 0) {
        m_fsw = new QFileSystemWatcher(this);
        m_fsw->addPath("/dev");
        if (QFileInfo::exists("/dev/serial/by-id")) m_fsw->addPath("/dev/serial/by-id");
        connect(m_fsw, &QFileSystemWatcher::directoryChanged, this, [this] { scheduleRescan(); });
        m_mode = QStringLiteral("watching the /dev folder (the kernel event socket could not be opened)");
    }
    m_now.usb = readUsbSerial();
    m_now.sound = readSoundCards();
    m_now.soundPorts = portsOf(m_now.sound);
    refreshBluetooth();

    // A pairing made or removed in the Bluetooth settings raises no kernel
    // device event. The Bluetooth service says it on the system bus: listen
    // there, and read the pairings again a moment after it speaks. If the
    // listener cannot run, pairings are read as before (device events, and
    // each time a form opens).
    m_btCoalesce = new QTimer(this); m_btCoalesce->setSingleShot(true); m_btCoalesce->setInterval(1500);
    connect(m_btCoalesce, &QTimer::timeout, this, [this] { refreshBluetooth(); });
    m_btWatch = new QProcess(this);
    connect(m_btWatch, &QProcess::readyReadStandardOutput, this, [this] {
        m_btWatch->readAllStandardOutput();                // the content is not needed
        if (!m_btCoalesce->isActive()) m_btCoalesce->start();   // one reading per burst of news
    });
    m_btWatch->setProcessChannelMode(QProcess::SeparateChannels);
    m_btWatch->start("dbus-monitor", {"--system", "type='signal',sender='org.bluez'"});
}

DeviceProbe::~DeviceProbe()
{
    if (m_sock >= 0) ::close(m_sock);
    if (m_bt) { m_bt->disconnect(this); m_bt->kill(); m_bt->waitForFinished(500); }
    if (m_btWatch) { m_btWatch->disconnect(this); m_btWatch->kill(); m_btWatch->waitForFinished(500); }
}

void DeviceProbe::onKernelEvent()
{
    char buf[8192];
    while (::recv(m_sock, buf, sizeof buf, 0) > 0) { }     // drain; the content is not needed
    scheduleRescan();
}

void DeviceProbe::scheduleRescan() { m_coalesce->start(); }

void DeviceProbe::rescan()
{
    const QList<UsbDevice> usb = readUsbSerial();
    const QList<SoundCard> cards = readSoundCards();
    const QSet<QString> snd = portsOf(cards);
    auto keys = [](const QList<UsbDevice> &l) { QStringList k; for (const UsbDevice &d : l) k << d.byId + "|" + d.node; k.sort(); return k; };
    const bool same = keys(usb) == keys(m_now.usb) && snd == m_now.soundPorts;
    m_now.usb = usb; m_now.sound = cards; m_now.soundPorts = snd;
    if (!same) emit changed();
    refreshBluetooth();                                    // a Bluetooth adapter may have come or gone
}

void DeviceProbe::refreshBluetooth()
{
    if (m_bt) { m_btAgain = true; return; }                // already asking: ask once more when it ends
    m_btStep = 0;
    m_bt = new QProcess(this);
    connect(m_bt, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, &DeviceProbe::onBtFinished);
    connect(m_bt, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart || !m_bt) return; // bluetoothctl is not installed
        m_bt->deleteLater(); m_bt = nullptr;
        if (m_now.btKnown) { m_now.btKnown = false; m_now.btPaired.clear(); emit changed(); }
    });
    m_bt->start("bluetoothctl", {"devices", "Paired"});
}

void DeviceProbe::onBtFinished(int code, QProcess::ExitStatus status)
{
    if (!m_bt) return;
    auto again = [this] { if (m_btAgain) { m_btAgain = false; refreshBluetooth(); } };
    // A query that FAILED says nothing about what is paired. It must never be
    // read as "nothing is paired" (that switched every Bluetooth radio off
    // when the adapter merely reset): the pairings become "not known".
    const QByteArray errText = m_bt->readAllStandardError();
    const QByteArray peek = m_bt->peek(4096);
    const bool failed = status != QProcess::NormalExit || code != 0
                     || peek.contains("No default controller") || errText.contains("No default controller")
                     || peek.contains("org.bluez.Error");
    if (failed && m_btStep != 0) {                         // (step 0 failing: an older bluetoothctl, try its spelling)
        QProcess *gone = m_bt; m_bt = nullptr; gone->deleteLater();
        if (m_btStep == 1 && m_btEmptyOk) {
            // the first spelling worked and listed nothing; this older spelling is just not known: none are paired
            const bool same = m_now.btKnown && m_now.btPaired.isEmpty();
            m_now.btKnown = true; m_now.btPaired.clear(); m_now.btNames.clear(); m_now.btConnected.clear();
            if (!same) emit changed();
        } else if (m_btStep == 1) {
            if (m_now.btKnown) { m_now.btKnown = false; m_now.btPaired.clear(); m_now.btConnected.clear(); emit changed(); }
        } else {                                           // "which are connected" failed: paired is still known
            const bool same = m_now.btKnown && m_btPairedNew == m_now.btPaired && m_now.btConnected.isEmpty();
            m_now.btKnown = true; m_now.btPaired = m_btPairedNew; m_now.btNames = m_btNamesNew; m_now.btConnected.clear();
            if (!same) emit changed();
        }
        again();
        return;
    }
    // "Device AA:BB:CC:DD:EE:FF Name of it"
    QSet<QString> macs; QMap<QString, QString> names;
    static const QRegularExpression re("^\\s*Device\\s+(\\S+)\\s*(.*)$");
    for (const QString &ln : QString::fromUtf8(m_bt->readAllStandardOutput()).split('\n')) {
        const QRegularExpressionMatch m = re.match(ln);
        if (m.hasMatch()) { macs.insert(m.captured(1).toLower()); names.insert(m.captured(1).toLower(), m.captured(2).trimmed()); }
    }
    QProcess *done = m_bt; m_bt = nullptr; done->deleteLater();
    auto ask = [this](int step, const QStringList &args) {
        m_btStep = step;
        m_bt = new QProcess(this);
        connect(m_bt, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, &DeviceProbe::onBtFinished);
        m_bt->start("bluetoothctl", args);
    };
    if (m_btStep == 0) m_btEmptyOk = !failed;
    if (m_btStep == 0 && (macs.isEmpty() || failed)) { ask(1, {"paired-devices"}); return; }   // older bluetoothctl
    if (m_btStep <= 1) {
        // PAIRED is known; now ask which of them have a live link. Not the same thing.
        m_btPairedNew = macs; m_btNamesNew = names;
        ask(2, {"devices", "Connected"});
        return;
    }
    const QSet<QString> connected = macs & m_btPairedNew;
    const bool same = m_now.btKnown && m_btPairedNew == m_now.btPaired && connected == m_now.btConnected;
    m_now.btKnown = true; m_now.btPaired = m_btPairedNew; m_now.btNames = m_btNamesNew; m_now.btConnected = connected;
    if (!same) emit changed();
    again();
}
