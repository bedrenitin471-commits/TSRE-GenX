// Nitin Consist Editor: engine list search and sorting. GPL 3.0 or later.
#ifndef ENGNAMESORT_H
#define ENGNAMESORT_H

#include <QString>
#include <QStringList>
#include <QRegularExpression>

namespace EngNameSort {

// "WAP-7", "WAP_7", "wap 7" and "WAP7" all become "wap7".
inline QString squash(const QString &s){
    static const QRegularExpression separators("[\\s_\\-]+");
    return s.toLower().remove(separators);
}

// Every typed word must be present, ignoring case, spaces, '-' and '_'.
inline bool matches(const QString &name, const QString &search){
    const QString hay = squash(name);
    const QStringList words = search.split(' ', Qt::SkipEmptyParts);
    for(const QString &word : words)
        if(!hay.contains(squash(word))) return false;
    return true;
}

// Locos: shed, then loco number. Everything else: by name, after the locos.
inline QString key(const QString &name){
    static const QStringList sheds = QString(
        "AJJ AJNI ABR ANGL ASN BGKT BIA BJU BKSC BNDM BRC BSP BZA CNB DLTB ED ET GD GMO GTL GY "
        "GZB HWH KJM KYN KZJ LDH LGD MLY PTRU PUNE ROU RPM SBC SDAH SPJ SRC SRE TATA TKD UBL "
        "VSKP VTA").split(' ');
    static const QRegularExpression separators("[\\s_\\-]+");
    static const QRegularExpression loco("(WA[GPM]|WD[GPMS])");
    static const QRegularExpression number("(?<!\\d)\\d{5}(?!\\d)");
    const QString upper = name.toUpper();
    if(upper.contains(loco)){
        const QStringList words = upper.split(separators, Qt::SkipEmptyParts);
        for(const QString &word : words){
            if(!sheds.contains(word)) continue;
            const QString n = number.match(upper).captured(0);
            return "0 " + word + " " + (n.isEmpty() ? QString("99999") : n) + " " + squash(name);
        }
    }
    return "1 " + squash(name);
}

}
#endif
