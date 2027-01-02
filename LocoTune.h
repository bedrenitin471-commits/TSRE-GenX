// Nitin Consist Editor: loco speed, power, brake and horn tuning. GPL 3.0 or later.
#ifndef LOCOTUNE_H
#define LOCOTUNE_H

#include <QString>
#include <QStringList>

namespace LocoTune {

struct Change {
    double speedKmph = 0;     // 0 = leave as is
    int powerPercent = 100;
    int brakePercent = 100;
    int gripPercent = 100;    // wheel/rail adhesion
    QString hornIn[3];        // cab sound .wav path; empty = leave as is
    QString hornOut[3];       // outside sound .wav path
    bool onlyThisLoco = true;
};

struct Info {
    double speedKmph = 0;
    QString externalSms, internalSms;   // empty if not found
    QString horn[3];                    // current internal .wav names
    QStringList files;                  // .eng and its include files
};

Info read(const QString &engFile);
bool apply(const QString &engFile, const Change &change, QString &message);
int restore(const QString &engFile);    // number of files put back

}
#endif
