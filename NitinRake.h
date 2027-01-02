// Nitin Consist Editor: saved rakes. GPL 3.0 or later.
#ifndef NITINRAKE_H
#define NITINRAKE_H

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QVector>

namespace NitinRake {

struct Unit {
    QString name, folder;
    int type = 0;                     // 1 = engine, 0 = wagon/coach
    bool flip = false, eot = false;
    int uid = 0;
    bool operator==(const Unit &o) const {
        return name == o.name && folder == o.folder && type == o.type
                && flip == o.flip && eot == o.eot && uid == o.uid;
    }
};

inline bool isEngine(const Unit &u){ return u.type == 1 && !u.eot; }

inline QString fileFor(const QString &dir, QString name){
    name.replace(QRegularExpression("[\\\\/:*?\"<>|]"), "_");
    return dir + "/" + name + ".rake";
}

inline bool save(const QString &file, const QVector<Unit> &units){
    QJsonArray list;
    for(const Unit &u : units)
        list << QJsonObject{{"name", u.name}, {"folder", u.folder}, {"type", u.type},
                            {"flip", u.flip}, {"eot", u.eot}};
    QDir().mkpath(QFileInfo(file).path());
    QFile f(file);
    if(!f.open(QIODevice::WriteOnly)) return false;
    const QByteArray data = QJsonDocument(list).toJson();
    return f.write(data) == data.size();
}

inline bool load(const QString &file, QVector<Unit> &units){
    QFile f(file);
    if(!f.open(QIODevice::ReadOnly)) return false;
    const QJsonArray list = QJsonDocument::fromJson(f.readAll()).array();
    for(const auto &v : list){
        const QJsonObject o = v.toObject();
        Unit u;
        u.name = o["name"].toString(); u.folder = o["folder"].toString();
        u.type = o["type"].toInt(); u.flip = o["flip"].toBool(); u.eot = o["eot"].toBool();
        units << u;
    }
    return !units.isEmpty();
}

inline QVector<Unit> enginesOnly(const QVector<Unit> &units){
    QVector<Unit> out;
    for(const Unit &u : units)
        if(isEngine(u)) out << u;
    return out;
}

// Number of engines in a row at the front, and at the rear (an EOT stays at the rear).
inline void ends(const QVector<Unit> &units, int &front, int &rear){
    front = 0; rear = 0;
    while(front < units.size() && isEngine(units[front])) ++front;
    while(rear < units.size() - front){
        const Unit &u = units[units.size() - 1 - rear];
        if(!isEngine(u) && !u.eot) break;
        ++rear;
    }
}

// New contents of a consist. Without withEngines, the consist keeps its own
// engines at both ends and gets only the rake's coaches or wagons between them.
inline QVector<Unit> replace(const QVector<Unit> &con, const QVector<Unit> &rake,
                             bool withEngines, int nextUid){
    int front = 0, rear = 0, rakeFront = 0, rakeRear = 0;
    if(!withEngines){
        ends(con, front, rear);
        ends(rake, rakeFront, rakeRear);
    }
    QVector<Unit> out = con.mid(0, front);
    for(Unit u : rake.mid(rakeFront, rake.size() - rakeFront - rakeRear)){
        u.uid = nextUid++;
        out << u;
    }
    out << con.mid(con.size() - rear);
    return out;
}

}
#endif
