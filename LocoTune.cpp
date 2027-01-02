// Nitin Consist Editor: loco speed, power, brake and horn tuning. GPL 3.0 or later.
#include "LocoTune.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <functional>

namespace {

const char *Backup = ".nitinbak";
const auto CI = QRegularExpression::CaseInsensitiveOption;
const int HornOn[3] = {8, 10, 4};     // Space, B, X (sander)
const int HornOff[3] = {9, 11, 5};

struct Text {
    QString s;
    bool utf16 = false;
    bool ok = false;
};

Text load(const QString &path){
    Text t;
    QFile f(path);
    if(!f.open(QIODevice::ReadOnly)) return t;
    const QByteArray b = f.readAll();
    t.utf16 = b.startsWith("\xff\xfe");
    if(t.utf16)
        t.s = QString::fromUtf16(reinterpret_cast<const char16_t*>(b.constData() + 2), (b.size() - 2) / 2);
    else
        t.s = QString::fromLatin1(b);
    t.ok = true;
    return t;
}

bool save(const QString &path, const Text &t){
    if(QFile::exists(path) && !QFile::exists(path + Backup) && !QFile::copy(path, path + Backup))
        return false;                  // never overwrite without a backup
    QByteArray b;
    if(t.utf16){
        b = QByteArray("\xff\xfe", 2);
        b.append(reinterpret_cast<const char*>(t.s.utf16()), t.s.size() * 2);
    } else {
        b = t.s.toLatin1();
    }
    QFile f(path);
    if(!f.open(QIODevice::WriteOnly)) return false;
    return f.write(b) == b.size();
}

// Position of the ")" matching the "(" at open, ignoring quoted text.
int closing(const QString &s, int open){
    int depth = 0;
    bool quoted = false;
    for(int i = open; i < s.size(); ++i){
        const QChar c = s.at(i);
        if(c == '"') quoted = !quoted;
        if(quoted) continue;
        if(c == '(') ++depth;
        else if(c == ')' && --depth == 0) return i;
    }
    return -1;
}

QString clean(const QString &dir, QString ref){
    ref.replace('\\', '/');
    return QDir::cleanPath(QDir(dir).absoluteFilePath(ref));
}

const QRegularExpression includeRx("\\binclude\\s*\\(\\s*\"?([^\")]+?)\"?\\s*\\)", CI);
const QRegularExpression soundRx("\\bSound\\s*\\(\\s*\"?([^\")]+?\\.sms)\"?\\s*\\)", CI);

void collect(const QString &file, QStringList &out){
    if(out.contains(file) || out.size() > 200) return;
    const Text t = load(file);
    if(!t.ok) return;
    out << file;
    auto it = includeRx.globalMatch(t.s);
    while(it.hasNext())
        collect(clean(QFileInfo(file).path(), it.next().captured(1)), out);
}

QString findSms(const QString &engFile, const QString &ref){
    const QString dir = QFileInfo(engFile).path();
    const QStringList tries{clean(dir + "/SOUND", ref), clean(dir + "/Sound", ref),
        clean(dir + "/sound", ref), clean(dir, ref)};
    for(const QString &p : tries)
        if(QFileInfo(p).isFile()) return p;
    return QString();
}

// The "Sound" in the Wagon block is the outside sound, the one in Engine is the cab sound.
void smsRefs(const QStringList &files, QString &external, QString &internal){
    static const QRegularExpression engineRx("\\bEngine\\s*\\(\\s*(?!\\))\\S+\\s+Wagon\\s*\\(", CI);
    const Text t = load(files.value(0));
    const int engineAt = t.s.indexOf(engineRx);
    auto it = soundRx.globalMatch(t.s);
    while(it.hasNext()){
        const auto m = it.next();
        const QString ref = m.captured(1);
        if(ref.compare("x.sms", Qt::CaseInsensitive) == 0) continue;
        if(engineAt >= 0 && m.capturedStart() > engineAt) internal = ref;
        else external = ref;
    }
}

QString number(double v){
    QString s = QString::number(v, 'f', 2);
    while(s.endsWith('0')) s.chop(1);
    if(s.endsWith('.')) s.chop(1);
    return s;
}

// Multiplies the first number inside every "key ( <number><unit> )".
void scaleKey(QString &s, const QString &key, double factor){
    if(factor == 1.0) return;
    const QRegularExpression rx("\\b" + key + "\\s*\\(\\s*([0-9]*\\.?[0-9]+(?:[eE][+-]?[0-9]+)?)", CI);
    int from = 0;
    while(true){
        const auto m = rx.match(s, from);
        if(!m.hasMatch()) return;
        const QString v = number(m.captured(1).toDouble() * factor);
        s.replace(m.capturedStart(1), m.capturedLength(1), v);
        from = m.capturedStart(1) + v.size();
    }
}

// Third number of "ORTSCurtius_Kniffler ( A B C D )" is the adhesion that
// remains at speed: raising it means less wheel slip.
void scaleGrip(QString &s, double factor){
    if(factor == 1.0) return;
    static const QRegularExpression rx(
        "\\bORTSCurtius_Kniffler\\s*\\(\\s*[0-9.]+\\s+[0-9.]+\\s+([0-9]*\\.?[0-9]+)", CI);
    int from = 0;
    while(true){
        const auto m = rx.match(s, from);
        if(!m.hasMatch()) return;
        const QString v = QString::number(m.captured(1).toDouble() * factor, 'f', 3);
        s.replace(m.capturedStart(1), m.capturedLength(1), v);
        from = m.capturedStart(1) + v.size();
    }
}

// Curve tables: "key ( throttle ( speed force speed force ... ) ... )".
void scaleCurves(QString &s, const QString &key, double speed, double force){
    if(speed == 1.0 && force == 1.0) return;
    const int at = s.indexOf(QRegularExpression("\\b" + key + "\\s*\\(", CI));
    if(at < 0) return;
    const int open = s.indexOf('(', at);
    const int end = closing(s, open);
    if(end < 0) return;
    static const QRegularExpression num("-?[0-9]*\\.?[0-9]+");
    QString body = s.mid(open + 1, end - open - 1);
    int from = 0;
    while(true){
        const int a = body.indexOf('(', from);
        if(a < 0) break;
        const int b = closing(body, a);
        if(b < 0) break;
        const QString pairs = body.mid(a + 1, b - a - 1);
        QString out;
        int last = 0, index = 0;
        auto it = num.globalMatch(pairs);
        while(it.hasNext()){
            const auto m = it.next();
            out += pairs.mid(last, m.capturedStart() - last);
            out += number(m.captured().toDouble() * (index++ % 2 == 0 ? speed : force));
            last = m.capturedEnd();
        }
        out += pairs.mid(last);
        body.replace(a + 1, b - a - 1, out);
        from = a + out.size() + 2;
    }
    s.replace(open + 1, end - open - 1, body);
}

double speedOf(const QString &s){
    static const QRegularExpression rx("\\bMaxVelocity\\s*\\(\\s*([0-9]*\\.?[0-9]+)\\s*([a-z/]*)", CI);
    const auto m = rx.match(s);
    if(!m.hasMatch()) return 0;
    const double v = m.captured(1).toDouble();
    const QString unit = m.captured(2).toLower();
    if(unit == "mph") return v * 1.609344;
    if(unit == "kmph" || unit == "km/h" || unit == "kph") return v;
    return v * 3.6;                    // m/s
}

void tune(QString &s, const LocoTune::Change &c, double ratio){
    const double power = c.powerPercent / 100.0, brake = c.brakePercent / 100.0;
    scaleKey(s, "MaxVelocity", ratio);
    scaleGrip(s, c.gripPercent / 100.0);
    for(const char *k : {"MaxPower", "MaxForce", "MaxContinuousForce"}) scaleKey(s, k, power);
    for(const char *k : {"MaxBrakeForce", "DynamicBrakesMaximumForce"}) scaleKey(s, k, brake);
    scaleCurves(s, "ORTSMaxTractiveForceCurves", ratio, power);
    scaleCurves(s, "ORTSDynamicBrakeForceCurves", 1.0, brake);
    // The overspeed limit has to move with the top speed, or it brakes the train.
    const int at = s.indexOf(QRegularExpression("\\bOverspeedMonitor\\s*\\(", CI));
    if(at >= 0 && ratio != 1.0){
        const int open = s.indexOf('(', at), end = closing(s, open);
        if(end > 0){
            QString block = s.mid(open, end - open + 1);
            scaleKey(block, "MonitoringDeviceCriticalLevel", ratio);
            scaleKey(block, "MonitoringDeviceTriggerOnOverspeed", ratio);
            s.replace(open, end - open + 1, block);
        }
    }
}

QString triggerWav(const QString &s, int id){
    const int at = s.indexOf(QRegularExpression(QString("\\bDiscrete_Trigger\\s*\\(\\s*%1(?![0-9])").arg(id), CI));
    if(at < 0) return QString();
    const int open = s.indexOf('(', at), end = closing(s, open);
    static const QRegularExpression file("\\bFile\\s*\\(\\s*\"([^\"]+)\"", CI);
    return file.match(s.mid(open, end - open)).captured(1);
}

// Points horn n at wav, adding the stream to every sound group that lacks it.
bool setHorn(QString &s, int n, const QString &wav){
    const QRegularExpression rx(QString("\\bDiscrete_Trigger\\s*\\(\\s*%1(?![0-9])").arg(HornOn[n]), CI);
    const QString eol = s.contains("\r\n") ? "\r\n" : "\n";
    static const QRegularExpression file("(\\bFile\\s*\\(\\s*\")[^\"]+(\")", CI);
    static const QRegularExpression streams("\\bStreams\\s*\\(\\s*([0-9]+)", CI);
    int from = 0;
    bool done = false;
    while(true){
        const auto group = streams.match(s, from);
        if(!group.hasMatch()) return done;
        const int open = s.indexOf('(', group.capturedStart());
        const int end = closing(s, open);
        if(end < 0) return false;
        QString block = s.mid(open, end - open + 1);
        bool found = false;
        int pos = 0;
        while(true){
            const auto m = rx.match(block, pos);
            if(!m.hasMatch()) break;
            const int a = block.indexOf('(', m.capturedStart()), b = closing(block, a);
            if(b < 0) return false;
            QString trigger = block.mid(a, b - a + 1);
            int f = 0;
            while(true){
                const auto w = file.match(trigger, f);
                if(!w.hasMatch()) break;
                const QString repl = w.captured(1) + wav + w.captured(2);
                trigger.replace(w.capturedStart(), w.capturedLength(), repl);
                f = w.capturedStart() + repl.size();
                found = true;
            }
            block.replace(a, b - a + 1, trigger);
            pos = a + trigger.size();
        }
        if(!found){
            const QStringList add{"",
                "\tStream (",
                "\t\tPriority ( 1 )",
                "\t\tVolume ( 1.0 )",
                "\t\tTriggers ( 2",
                QString("\t\t\tDiscrete_Trigger ( %1 StartLoopRelease ( 1 File ( \"%2\" -1 ) SelectionMethod ( SequentialSelection ) ) )").arg(HornOn[n]).arg(wav),
                QString("\t\t\tDiscrete_Trigger ( %1 ReleaseLoopReleaseWithJump () )").arg(HornOff[n]),
                "\t\t)",
                "\t)", ""};
            block.insert(block.size() - 1, add.join(eol));
            const auto count = streams.match("Streams " + block);
            const int start = count.capturedStart(1) - 8, length = count.capturedLength(1);
            block.replace(start, length, QString::number(count.captured(1).toInt() + 1));
        }
        s.replace(open, end - open + 1, block);
        from = open + block.size();
        done = true;
    }
}

QString tag(const QString &engFile){
    QString t = QFileInfo(engFile).completeBaseName();
    t.replace(QRegularExpression("[^A-Za-z0-9_-]"), "_");
    return "__nitin_" + t;
}

QString ownCopy(const QString &file, const QString &engFile){
    const QFileInfo f(file);
    if(f.completeBaseName().endsWith(tag(engFile))) return file;
    return f.path() + "/" + f.completeBaseName() + tag(engFile) + "." + f.suffix();
}

// "ref" rewritten to name the file "target" in the same folder as before.
QString renamed(QString ref, const QString &target){
    const int slash = qMax(ref.lastIndexOf('/'), ref.lastIndexOf('\\'));
    return ref.left(slash + 1) + QFileInfo(target).fileName();
}

}

namespace LocoTune {

Info read(const QString &engFile){
    Info info;
    collect(QDir::cleanPath(engFile), info.files);
    for(const QString &f : info.files){
        const double v = speedOf(load(f).s);
        if(v > 0) info.speedKmph = v;
    }
    QString external, internal;
    smsRefs(info.files, external, internal);
    if(!external.isEmpty()) info.externalSms = findSms(engFile, external);
    if(!internal.isEmpty()) info.internalSms = findSms(engFile, internal);
    const Text in = load(info.internalSms);
    for(int i = 0; i < 3; ++i) info.horn[i] = triggerWav(in.s, HornOn[i]);
    return info;
}

bool apply(const QString &path, const Change &c, QString &message){
    const QString engFile = QDir::cleanPath(path);
    const Info info = read(engFile);
    if(info.files.isEmpty()){ message = "Engine file nahi khuli: " + path; return false; }
    const double ratio = (c.speedKmph > 0 && info.speedKmph > 0) ? c.speedKmph / info.speedKmph : 1.0;

    QHash<QString, Text> out;            // new path -> new content, written at the end
    QSet<QString> visited;
    QHash<QString, QString> moved;       // old path -> new path
    std::function<QString(const QString&)> visit = [&](const QString &file) -> QString {
        if(visited.contains(file)) return moved.value(file, file);
        visited.insert(file);
        Text t = load(file);
        if(!t.ok) return file;
        const QString before = t.s;
        tune(t.s, c, ratio);
        int from = 0;
        while(true){
            const auto m = includeRx.match(t.s, from);
            if(!m.hasMatch()) break;
            const QString ref = m.captured(1), child = clean(QFileInfo(file).path(), ref);
            const QString next = visit(child);
            QString newRef = ref;
            if(next != child) newRef = renamed(ref, next);
            t.s.replace(m.capturedStart(1), m.capturedLength(1), newRef);
            from = m.capturedStart(1) + newRef.size();
        }
        if(t.s == before) return file;
        const QString dest = (c.onlyThisLoco && file != engFile) ? ownCopy(file, engFile) : file;
        out.insert(dest, t);
        moved.insert(file, dest);
        return dest;
    };
    visit(engFile);

    // Horns: both the cab and the outside sound file.
    QStringList copies;                  // pairs of source wav, destination
    QString externalRef, internalRef;
    smsRefs(info.files, externalRef, internalRef);
    for(int side = 0; side < 2; ++side){
        const QString *horns = side == 0 ? c.hornIn : c.hornOut;
        if(horns[0].isEmpty() && horns[1].isEmpty() && horns[2].isEmpty()) continue;
        const QString sms = side == 0 ? info.internalSms : info.externalSms;
        const QString ref = side == 0 ? internalRef : externalRef;
        if(sms.isEmpty()){
            message = QString(side == 0 ? "Andar" : "Bahar") + " ki sound (.sms) file nahi mili.";
            return false;
        }
        Text t = load(sms);
        for(int i = 0; i < 3; ++i){
            if(horns[i].isEmpty()) continue;
            const QFileInfo wav(horns[i]);
            if(!wav.isFile()){ message = "Awaaz file nahi mili: " + horns[i]; return false; }
            QString name = wav.fileName();
            const QString dest = QFileInfo(sms).path() + "/" + name;
            if(QFile::exists(dest) && QFileInfo(dest).size() != wav.size()) name = "nitin_" + name;
            copies << wav.absoluteFilePath() << QFileInfo(sms).path() + "/" + name;
            if(!setHorn(t.s, i, name)){ message = "Is sound file mein horn nahi lag paya: " + sms; return false; }
        }
        const QString dest = c.onlyThisLoco ? ownCopy(sms, engFile) : sms;
        out.insert(dest, t);
        if(dest != sms){
            if(!out.contains(engFile)) out.insert(engFile, load(engFile));
            QString &s = out[engFile].s;
            auto it = soundRx.globalMatch(s);
            QList<QRegularExpressionMatch> matches;
            while(it.hasNext()) matches << it.next();
            for(int i = matches.size() - 1; i >= 0; --i)
                if(matches[i].captured(1) == ref)
                    s.replace(matches[i].capturedStart(1), matches[i].capturedLength(1), renamed(ref, dest));
        }
    }

    if(out.isEmpty()){ message = "Kuch badalne ko nahi tha."; return false; }
    for(int i = 0; i < copies.size(); i += 2)
        if(!QFile::exists(copies[i + 1]) && !QFile::copy(copies[i], copies[i + 1])){
            message = "Awaaz file copy nahi hui: " + copies[i + 1];
            return false;
        }
    // The .eng is written last, so it never points at a file that is not there.
    QStringList order = out.keys();
    if(order.removeOne(engFile)) order << engFile;
    for(const QString &file : order)
        if(!save(file, out[file])){ message = "Save nahi hua: " + file; return false; }
    message = QString("Ho gaya. %1 file badli gayi. Purani file ka backup %2 naam se rakha hai.")
            .arg(order.size()).arg(Backup);
    return true;
}

int restore(const QString &path){
    const QString engFile = QDir::cleanPath(path);
    int count = 0;
    auto back = [&count](const QString &file){
        if(!QFile::exists(file + Backup)) return;
        QFile::remove(file);
        if(QFile::rename(file + Backup, file)) ++count;
    };
    back(engFile);                       // first, so that it names the originals again
    const Info info = read(engFile);
    for(const QString &f : info.files) back(f);
    if(!info.internalSms.isEmpty()) back(info.internalSms);
    if(!info.externalSms.isEmpty()) back(info.externalSms);
    return count;
}

}
