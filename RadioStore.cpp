//
// QtRadioConfig — RadioStore.cpp
// Author : Sylvain Deguire (VA2OPS)
//
#include "RadioStore.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QRegularExpression>
#include <algorithm>

// ---------------------------------------------------------------------------
// small helpers
// ---------------------------------------------------------------------------
static QString str(const QJsonObject &o, const char *key)
{
    return o.value(QLatin1String(key)).toString().trimmed();
}

QJsonObject UsbDevice::toJson() const
{
    return QJsonObject{{"serial", serial}, {"name", name}, {"vid_pid", vidPid},
                       {"port_path", portPath}, {"by_id", byId}, {"node", node}};
}

QJsonObject SoundCard::toJson() const
{
    return QJsonObject{{"port_path", portPath}, {"name", name}, {"card_id", cardId}};
}

// Same table as the supervisor's and the classic Radio Configuration's: the
// levels the old per-radio audio scripts used to set. Keep the three in step.
AudioView RadioStore::audioView(const QJsonObject &data)
{
    struct Known { const char *script; int out, monitor, in; const char *agc; const char *ctl; };
    static const Known known[] = {
        {"yaesu-ft857d.sh",    42, 52, 25, "off", "Speaker"},
        {"xiegu-x6100.sh",     42, 52, 31, "off", "Speaker"},
        {"lab599-tx500mp.sh",  92, 52, 31, "off", "Speaker"},
        {"bg2fx-fx4cr.sh",     31, 67, 67, "off", "PCM"},
        {"icom-ic7200.sh",     96, -1, -1, "",    "PCM"},
        {"icom-ic7300.sh",     96, -1, -1, "",    "PCM"},
        {"digirig-lite-ht.sh", 100, 0, 27, "",    "Speaker"},
    };
    AudioView v;
    const QJsonObject audio = data.value("audio").toObject();
    const QJsonObject lv = audio.value("levels").toObject();
    auto pct = [&lv](const char *k) {
        const QJsonValue x = lv.value(QLatin1String(k));
        bool ok = false; int n = -1;
        if (x.isDouble()) { n = int(x.toDouble()); ok = true; }
        else if (x.isString() && !x.toString().trimmed().isEmpty()) n = int(x.toString().trimmed().toDouble(&ok));
        return ok ? qBound(0, n, 100) : -1;
    };
    v.out = pct("out"); v.in = pct("in"); v.monitor = pct("monitor");
    const QString agc = lv.value("agc").toString().toLower();
    if (agc == "on" || agc == "off") v.agc = agc;
    if (v.out >= 0 && lv.value("out_control").toString() == "PCM") v.outControl = "PCM";
    const bool stored = v.out >= 0 || v.in >= 0 || v.monitor >= 0 || !v.agc.isEmpty();
    if (stored) return v;
    // "Leave every level as it is" is a choice of its own, stored as such: the
    // sound card is then not touched at all when a mode starts.
    if (lv.value("leave").toBool()) return v;

    const QString script = audio.value("script").toString().trimmed();
    if (!script.isEmpty()) {
        const QString base = script.section('/', -1);
        for (const Known &k : known)
            if (base == QLatin1String(k.script)) {
                v.out = k.out; v.monitor = k.monitor; v.in = k.in; v.agc = k.agc; v.outControl = k.ctl;
                return v;
            }
        v.ownScript = script;                       // the operator's own script: kept, not replaced
        return v;
    }
    // Nothing stored: show the levels that ARE applied.
    v.out = 42; v.monitor = 52; v.in = 31; v.agc = "off";
    if (data.contains("audio_usb") && usbKeys(data.value("usb").toObject()).isEmpty()) v.monitor = 0;
    return v;
}

QJsonObject RadioStore::audioLevels(const AudioView &v)
{
    QJsonObject lv;
    if (v.out >= 0)     lv["out"] = qBound(0, v.out, 100);
    if (v.monitor >= 0) lv["monitor"] = qBound(0, v.monitor, 100);
    if (v.in >= 0)      lv["in"] = qBound(0, v.in, 100);
    if (v.out >= 0 && v.outControl == "PCM") lv["out_control"] = "PCM";
    if (v.agc == "on" || v.agc == "off") lv["agc"] = v.agc;
    return lv;
}

QString UsbDevice::label() const
{
    QString s = name.isEmpty() ? byId : name;
    if (!serial.isEmpty()) s += " [" + serial + "]";
    return s;
}

QString Radio::name() const
{
    const QString n = (str(data, "vendor") + " " + str(data, "model")).trimmed();
    return n.isEmpty() ? file : n;
}

RadioStore::RadioStore(const QString &systemDir, const QString &userDir)
    : m_sys(systemDir), m_user(userDir) {}

// ---------------------------------------------------------------------------
// identity
// ---------------------------------------------------------------------------
QSet<QString> RadioStore::usbKeys(const QJsonObject &usb)
{
    // serial / by-id identify the adapter. The node (/dev/ttyUSBn) is NOT an
    // identity - unplug an adapter and its name goes to the next one - so it
    // only counts when nothing better is stored.
    QSet<QString> k;
    const QString serial = str(usb, "serial"), byId = str(usb, "by_id");
    if (!serial.isEmpty()) k.insert("serial:" + serial);
    if (!byId.isEmpty())   k.insert("byid:" + byId);
    if (!k.isEmpty()) return k;
    const QString node = str(usb, "node");
    if (!node.isEmpty()) k.insert("node:" + node);
    return k;
}

QSet<QString> RadioStore::ifaceKeys(const QJsonObject &data)
{
    QSet<QString> k = usbKeys(data.value("usb").toObject());
    const QString port = str(data.value("audio_usb").toObject(), "port_path");
    if (!port.isEmpty()) k.insert("audio:" + port);
    // A Bluetooth device is an interface too: one enabled radio per handheld.
    const QString mac = str(data.value("bluetooth").toObject(), "mac").toLower();
    if (!mac.isEmpty()) k.insert("bt:" + mac);
    return k;
}

bool RadioStore::hasDevice(const QJsonObject &data)
{
    return !ifaceKeys(data).isEmpty()
        || !str(data.value("bluetooth").toObject(), "mac").isEmpty();
}

bool RadioStore::isEnabled(const QJsonObject &data)
{
    // Enabled unless explicitly switched off (old profiles have no field).
    const QJsonValue v = data.value("enabled");
    return !(v.isBool() && v.toBool() == false);
}

bool RadioStore::usbPresent(const QJsonObject &usb, const QList<UsbDevice> &devs)
{
    const QString byId = str(usb, "by_id"), serial = str(usb, "serial"), node = str(usb, "node");
    for (const UsbDevice &d : devs) {
        if (!byId.isEmpty() && d.byId == byId) return true;
        if (!serial.isEmpty() && (d.serial == serial || d.byId.contains(serial))) return true;
        if (serial.isEmpty() && byId.isEmpty() && !node.isEmpty() && d.node == node) return true;
    }
    return false;
}

bool RadioStore::devicePresent(const QJsonObject &data, const Presence &p, QString *whyNot)
{
    auto no = [&](const QString &why) { if (whyNot) *whyNot = why; return false; };
    if (data.contains("bluetooth")) {
        const QString mac = str(data.value("bluetooth").toObject(), "mac").toLower();
        if (mac.isEmpty()) return no("no Bluetooth device (MAC address) has been picked for it yet");
        if (!p.btKnown)    return no("the Bluetooth pairings could not be read");
        if (p.btPaired.contains(mac)) return true;
        return no("it is not paired with this computer in Bluetooth");
    }
    const QJsonObject usb = data.value("usb").toObject();
    if (!usbKeys(usb).isEmpty()) {
        if (usbPresent(usb, p.usb)) return true;
        return no("its USB device was not detected");
    }
    const QString port = str(data.value("audio_usb").toObject(), "port_path");
    if (!port.isEmpty()) {
        if (p.soundPorts.contains(port)) return true;
        return no("its sound interface is not plugged in");
    }
    return no("no interface has been picked for it yet");
}

// ---------------------------------------------------------------------------
// reading
// ---------------------------------------------------------------------------
bool RadioStore::readFile(const QString &file, QJsonObject *out) const
{
    // The operator's own copy wins over a factory file of the same name.
    // But when the operator's copy exists and cannot be read, the answer is
    // "cannot be read" - never the factory data shown as the operator's radio.
    const bool own = QFileInfo::exists(m_user + "/" + file);
    for (const QString &dir : {m_user, m_sys}) {
        if (own && dir != m_user) break;
        QFile f(dir + "/" + file);
        if (!f.open(QIODevice::ReadOnly)) continue;
        QJsonParseError e;
        const QJsonDocument d = QJsonDocument::fromJson(f.readAll(), &e);
        if (e.error != QJsonParseError::NoError || !d.isObject()) continue;
        *out = d.object();
        return true;
    }
    return false;
}

QStringList RadioStore::damaged() const
{
    QStringList out;
    for (const QString &name : QDir(m_user).entryList({"*.json"}, QDir::Files, QDir::Name)) {
        QFile f(m_user + "/" + name);
        if (!f.open(QIODevice::ReadOnly)) { out << name + ": " + f.errorString(); continue; }
        QJsonParseError e;
        const QJsonDocument d = QJsonDocument::fromJson(f.readAll(), &e);
        if (e.error != QJsonParseError::NoError)
            out << QString("%1: %2 (near character %3)").arg(name, e.errorString()).arg(e.offset);
        else if (!d.isObject())
            out << name + ": it does not hold a radio";
    }
    return out;
}

bool RadioStore::isSavedFile(const QString &file) const
{
    return QFileInfo::exists(m_user + "/" + file) || QFileInfo(m_sys + "/" + file).isSymLink();
}

QList<Radio> RadioStore::load() const
{
    QMap<QString, Radio> all;
    const QStringList filter{"*.json"};
    for (const QString &name : QDir(m_user).entryList(filter, QDir::Files, QDir::Name)) {
        Radio r; r.file = name; r.saved = true;
        if (readFile(name, &r.data)) all.insert(name, r);
    }
    for (const QString &name : QDir(m_sys).entryList(filter, QDir::Files | QDir::System, QDir::Name)) {
        if (name.startsWith("active-radio") || all.contains(name)) continue;
        Radio r; r.file = name; r.saved = QFileInfo(m_sys + "/" + name).isSymLink();
        if (readFile(name, &r.data)) all.insert(name, r);
    }
    QList<Radio> out = all.values();
    std::sort(out.begin(), out.end(), [](const Radio &a, const Radio &b) {
        return a.name().toLower() < b.name().toLower(); });
    return out;
}

QList<Radio> RadioStore::factoryModels() const
{
    // Plain files of the system folder, plus the factory files that were set
    // aside when a saved radio took their name. Never hidden.
    QMap<QString, Radio> all;
    auto take = [&all](const QString &path, const QString &name) {
        if (all.contains(name)) return;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return;
        const QJsonDocument d = QJsonDocument::fromJson(f.readAll());
        if (!d.isObject()) return;
        Radio r; r.file = name; r.data = d.object(); r.saved = false;
        all.insert(name, r);
    };
    const QStringList filter{"*.json"};
    for (const QString &name : QDir(m_sys).entryList(filter, QDir::Files | QDir::System, QDir::Name)) {
        if (name.startsWith("active-radio") || QFileInfo(m_sys + "/" + name).isSymLink()) continue;
        take(m_sys + "/" + name, name);
    }
    for (const QString &name : QDir(m_user + "/.factory").entryList(filter, QDir::Files, QDir::Name))
        take(m_user + "/.factory/" + name, name);
    QList<Radio> out = all.values();
    std::sort(out.begin(), out.end(), [](const Radio &a, const Radio &b) {
        return a.name().toLower() < b.name().toLower(); });
    return out;
}

bool RadioStore::find(const QString &file, Radio *out) const
{
    Radio r; r.file = file; r.saved = isSavedFile(file);
    if (!readFile(file, &r.data)) return false;
    if (out) *out = r;
    return true;
}

QSet<QString> RadioStore::physicalKeys(const QJsonObject &data, const Presence *p)
{
    QSet<QString> k = ifaceKeys(data);
    if (!p) return k;
    const QJsonObject usb = data.value("usb").toObject();
    if (usbKeys(usb).isEmpty()) return k;
    // the present device that is this radio's adapter: same by-id name first, else its serial
    const QString byId = str(usb, "by_id");
    const UsbDevice *mine = nullptr;
    for (const UsbDevice &d : p->usb) if (!byId.isEmpty() && d.byId == byId) { mine = &d; break; }
    if (!mine) for (const UsbDevice &d : p->usb) if (usbPresent(usb, {d})) { mine = &d; break; }
    if (mine && !mine->soundPort.isEmpty()) k.insert("audio:" + mine->soundPort);
    return k;
}

QList<Radio> RadioStore::usersOf(const QJsonObject &dataWithIface, const QString &exceptFile, const Presence *p) const
{
    QList<Radio> out;
    const QSet<QString> mine = physicalKeys(dataWithIface, p);
    if (mine.isEmpty()) return out;
    for (const Radio &r : load()) {
        if (!r.saved || r.file == exceptFile) continue;
        if (physicalKeys(r.data, p).intersects(mine)) out.append(r);
    }
    return out;
}

// ---------------------------------------------------------------------------
// names
// ---------------------------------------------------------------------------
QString RadioStore::slugify(const QString &text)
{
    QString t = text.toLower().trimmed();
    t.remove(QRegularExpression("[()]+"));
    t.replace(QRegularExpression("[^a-z0-9]+"), "-");
    t.replace(QRegularExpression("-+"), "-");
    while (t.startsWith('-')) t.remove(0, 1);
    while (t.endsWith('-')) t.chop(1);
    return t;
}

static QString numberedModel(const QString &model, int n)
{
    // 'FT-897D (DigiRig)', 2 -> 'FT-897D 2 (DigiRig)';  'QMX', 2 -> 'QMX 2'
    static const QRegularExpression re("^(.*?)\\s*(\\([^()]*\\))\\s*$");
    const QRegularExpressionMatch m = re.match(model);
    if (m.hasMatch() && !m.captured(1).trimmed().isEmpty())
        return QString("%1 %2 %3").arg(m.captured(1).trimmed()).arg(n).arg(m.captured(2));
    return QString("%1 %2").arg(model.trimmed()).arg(n);
}

QString RadioStore::uniqueModel(const QString &vendor, const QString &modelIn, const QString &originalFile) const
{
    // Two saved radios can never share a name: the id and the file name come
    // from vendor + model, so a second one would overwrite the first.
    auto taken = [&](const QString &mod) {
        const QString id = slugify(vendor + "-" + mod);
        for (const QString &fn : {id + ".json", id + ".bt.json"})
            if (fn != originalFile && isSavedFile(fn)) return true;
        return false;
    };
    const QString model = modelIn.trimmed();
    if (!taken(model)) return model;
    QString root = model;
    static const QRegularExpression re("^(.*\\S)\\s+(\\d{1,2})(\\s*\\([^()]*\\))?\\s*$");
    const QRegularExpressionMatch m = re.match(model);
    if (m.hasMatch()) {
        const QString cand = (m.captured(1) + (m.captured(3).isEmpty() ? QString() : " " + m.captured(3).trimmed())).trimmed();
        const QString cid = slugify(vendor + "-" + cand);
        if (taken(cand) || cid + ".json" == originalFile || cid + ".bt.json" == originalFile) root = cand;
    }
    for (int n = 2; n < 100; ++n) {
        const QString cand = numberedModel(root, n);
        if (!taken(cand)) return cand;
    }
    return model;
}

// ---------------------------------------------------------------------------
// writing
// ---------------------------------------------------------------------------
bool RadioStore::writeRadio(const QString &file, const QJsonObject &data, QString *err, QString *warn)
{
    if (!QDir().mkpath(m_user)) { if (err) *err = "cannot create " + m_user; return false; }
    const QString userPath = m_user + "/" + file, sysPath = m_sys + "/" + file;

    // A factory file has this very name: it is set aside FIRST, so removing the
    // saved radio brings it back. If that copy cannot be made, nothing is
    // written at all - the factory model is never traded for a failed copy.
    const QFileInfo si(sysPath);
    const bool factoryThere = !si.isSymLink() && si.exists();
    if (factoryThere) {
        const QString keep = m_user + "/.factory";
        if (!QDir().mkpath(keep)) {
            if (err) *err = "the folder " + keep + " (where the factory model is kept) could not be created";
            return false;
        }
        if (!QFileInfo::exists(keep + "/" + file) && !QFile::copy(sysPath, keep + "/" + file)) {
            if (err) *err = "the factory model could not be kept aside in " + keep;
            return false;
        }
    }

    QSaveFile f(userPath);                                  // whole file or nothing
    if (!f.open(QIODevice::WriteOnly)) { if (err) *err = f.errorString(); return false; }
    f.write(QJsonDocument(data).toJson(QJsonDocument::Indented));
    if (!f.commit()) { if (err) *err = f.errorString(); return false; }

    // The supervisor reads the system folder: the radio must be reachable
    // there, as a link to the operator's file.
    if (si.isSymLink()) {
        if (si.symLinkTarget() == QFileInfo(userPath).absoluteFilePath()) return true;
        QFile::remove(sysPath);
    } else if (factoryThere) {
        QFile::remove(sysPath);
    }
    if (!QFile::link(QFileInfo(userPath).absoluteFilePath(), sysPath)) {
        // The radio IS saved. Saying "could not save" made the operator save
        // again, and each try created one more numbered radio.
        const QString text = file + " was saved, but its link in " + m_sys + " could not be made: the modes will not see this radio";
        if (warn) { *warn = text; return true; }
        if (err) *err = text;
        return false;
    }
    return true;
}

bool RadioStore::writeEnabled(const QString &file, bool on, QString *err, QString *warn)
{
    QJsonObject d;
    if (!readFile(file, &d)) { if (err) *err = "cannot read " + file; return false; }
    d["enabled"] = on;                                       // this key only
    return writeRadio(file, d, err, warn);
}

Outcome RadioStore::save(const QString &originalFile, QJsonObject data, const Presence &p, const SaveOptions &o)
{
    Outcome out;
    const QString vendor = str(data, "vendor");
    QString model = str(data, "model");
    if (vendor.isEmpty()) { out.message = "The brand is required."; return out; }
    if (model.isEmpty())  { out.message = "The model is required."; return out; }

    const bool editingSaved = !originalFile.isEmpty() && isSavedFile(originalFile);
    QJsonObject before;
    if (!originalFile.isEmpty()) readFile(originalFile, &before);

    model = uniqueModel(vendor, model, editingSaved ? originalFile : QString());
    const QString id = slugify(vendor + "-" + model);
    const QString file = id + (data.contains("bluetooth") ? ".bt.json" : ".json");
    data["vendor"] = vendor; data["model"] = model; data["id"] = id;

    // The interface: an empty block is no block; a CAT adapter is the identity
    // and its sound card follows it.
    if (usbKeys(data.value("usb").toObject()).isEmpty()) data.remove("usb");
    else                                                  data.remove("audio_usb");
    if (str(data.value("audio_usb").toObject(), "port_path").isEmpty()) data.remove("audio_usb");

    const bool hasDev = hasDevice(data);

    // What a device reports about itself ends up in a system rule written as
    // root when the radio is bound. A serial number or name with quotes,
    // commas or control characters is refused here - never passed on.
    {
        static const QRegularExpression unsafe("[\\x00-\\x1f\"',;\\\\$`{}]");
        const QJsonObject u = data.value("usb").toObject();
        for (const char *key : {"serial", "by_id", "node"})
            if (unsafe.match(u.value(QLatin1String(key)).toString()).hasMatch()) {
                out.message = QString("This USB device reports an unusual %1 (\"%2\") that cannot be used safely to "
                                      "bind a radio. Nothing was changed.").arg(key, u.value(QLatin1String(key)).toString().left(60));
                return out;
            }
    }

    // Rule 5 - taking the device away is confirmed, with the radio named.
    if (editingSaved && hasDevice(before) && !hasDev && !o.confirmUnbind) {
        Radio b; b.file = originalFile; b.data = before;
        out.needConfirm = true; out.confirmKey = "unbind";
        out.message = QString("You are about to REMOVE the device from %1.\n\n"
                              "It will be un-bound and saved DISABLED. No other radio is changed.\n\n"
                              "Is %1 the radio you mean?").arg(b.name());
        return out;
    }

    // Rule 3 - enabled means: has its device, and it is here.
    bool enabled = isEnabled(data);
    if (!hasDev) enabled = false;
    if (enabled) {
        QString why;
        if (!devicePresent(data, p, &why)) {
            out.message = QString("This radio cannot be enabled: %1. Switch \"Radio enabled\" off to "
                                  "save it disabled, or connect it first. Nothing was changed.").arg(why);
            return out;
        }
    }
    data["enabled"] = enabled;

    // Rule 4 - one enabled radio per interface.
    QList<Radio> others;
    if (enabled)
        for (const Radio &r : usersOf(data, editingSaved ? originalFile : QString(), &p))
            if (isEnabled(r.data)) others.append(r);
    if (!others.isEmpty()) {
        const bool sameAsBefore = editingSaved && physicalKeys(before, &p).intersects(physicalKeys(data, &p));
        if (!sameAsBefore && !o.confirmDisableOthers) {
            QStringList names; for (const Radio &r : others) names << r.name();
            out.needConfirm = true; out.confirmKey = "disableOthers";
            out.message = QString("This interface is used by %1.\n\nUse it for this radio and "
                                  "switch %1 off?").arg(names.join(", "));
            return out;
        }
    }

    // ---- nothing was written before this line ------------------------------
    QString err, warn;
    if (!writeRadio(file, data, &err, &warn)) { out.message = "Could not save: " + err + ". Nothing was changed."; return out; }
    out.written << file;
    out.file = file;
    if (!warn.isEmpty()) out.warnings << warn;

    // Renamed: the old name goes (its factory file, if one was set aside, comes back).
    if (editingSaved && originalFile != file) {
        const Outcome gone = remove(originalFile);
        out.removed << gone.removed;
        if (!gone.ok)
            out.warnings << QString("The radio was saved under its new name, but its old file %1 could not be removed (%2): "
                                    "it is still in the list.").arg(originalFile, gone.message);
    }
    for (const Radio &r : others) {
        if (r.file == file) continue;
        QString e2, w2;
        if (writeEnabled(r.file, false, &e2, &w2)) { out.written << r.file; out.disabledOthers << r.name(); }
        else out.warnings << QString("%1 could NOT be switched off (%2): two radios are now enabled on the same "
                                     "interface. Switch one of them off.").arg(r.name(), e2);
    }
    out.ok = true;
    return out;
}

Outcome RadioStore::setEnabled(const QString &file, bool on, const Presence &p)
{
    Outcome out; out.file = file;
    Radio r;
    if (!find(file, &r)) { out.message = "Radio not found."; return out; }
    if (!r.saved) { out.message = "Open this radio and save it first - a factory model cannot be switched."; return out; }
    QString err, warn;
    if (!on) {
        if (!writeEnabled(file, false, &err, &warn)) { out.message = "Could not write the radio file: " + err; return out; }
        if (!warn.isEmpty()) out.warnings << warn;
        out.written << file; out.ok = true; return out;
    }
    QString why;
    if (!devicePresent(r.data, p, &why)) {
        out.message = QString("%1 cannot be enabled: %2.").arg(r.name(), why);
        if (!usbKeys(r.data.value("usb").toObject()).isEmpty()) {
            if (!p.usb.isEmpty()) {
                out.rebind = true;
                out.message += " The adapter this radio is bound to is not connected to this computer. "
                               "Pick the USB device that is connected, then Save.";
            } else {
                out.message += " No USB radio interface is connected right now: connect one, then try again.";
            }
        }
        out.message += " Nothing was changed.";
        return out;
    }
    QList<Radio> others;
    for (const Radio &u : usersOf(r.data, file, &p)) if (isEnabled(u.data)) others.append(u);
    if (!writeEnabled(file, true, &err, &warn)) { out.message = "Could not write the radio file: " + err; return out; }
    if (!warn.isEmpty()) out.warnings << warn;
    out.written << file;
    for (const Radio &u : others) {
        QString e2, w2;
        if (writeEnabled(u.file, false, &e2, &w2)) { out.written << u.file; out.disabledOthers << u.name(); }
        else out.warnings << QString("%1 could NOT be switched off (%2): two radios are now enabled on the same "
                                     "interface. Switch one of them off.").arg(u.name(), e2);
    }
    out.ok = true;
    return out;
}

Outcome RadioStore::remove(const QString &file)
{
    Outcome out; out.file = file;
    if (!isSavedFile(file)) {
        out.message = "This is a factory radio model - it stays in the \"Add a radio\" list. "
                      "Only radios you saved can be removed.";
        return out;
    }
    const QString userPath = m_user + "/" + file, sysPath = m_sys + "/" + file;
    if (QFileInfo(sysPath).isSymLink()) QFile::remove(sysPath);
    if (QFileInfo::exists(userPath) && !QFile::remove(userPath)) {
        out.message = "Could not remove " + userPath; return out;
    }
    out.removed << file;
    // The factory file that was set aside when this radio was saved comes back.
    const QString kept = m_user + "/.factory/" + file;
    if (QFileInfo::exists(kept) && !QFileInfo::exists(sysPath) && QFile::copy(kept, sysPath))
        QFile::remove(kept);
    out.ok = true;
    return out;
}

QStringList RadioStore::reconcile(const Presence &p, QStringList *written)
{
    QStringList off;
    for (const Radio &r : load()) {
        if (!r.saved || !isEnabled(r.data)) continue;
        if (hasDevice(r.data) && devicePresent(r.data, p)) continue;
        // A Bluetooth radio is left alone while the pairings cannot be read:
        // "unknown" is not "absent".
        if (r.data.contains("bluetooth") && !p.btKnown
            && !str(r.data.value("bluetooth").toObject(), "mac").isEmpty()) continue;
        QString err, warn;
        if (writeEnabled(r.file, false, &err, &warn)) {
            off << r.name();
            if (written) *written << r.file;
        }
    }
    return off;
}
