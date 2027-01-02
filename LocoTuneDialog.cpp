// Nitin Consist Editor: the "Loco Tuning" window. GPL 3.0 or later.
#include "LocoTuneDialog.h"
#include "LocoTune.h"

#include <QtWidgets>
#ifdef Q_OS_WIN
#include <windows.h>
#include <mmsystem.h>
#endif

static void playWav(const QString &path){
#ifdef Q_OS_WIN
    const QString native = QDir::toNativeSeparators(path);
    PlaySoundW(reinterpret_cast<LPCWSTR>(native.utf16()), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
#else
    Q_UNUSED(path);
#endif
}

// A .wav chooser with Browse and Play buttons.
static QLineEdit *wavRow(QFormLayout *form, const QString &label, const QString &startDir, QWidget *parent){
    QLineEdit *edit = new QLineEdit;
    edit->setPlaceholderText("khaali = jaisa hai waisa");
    QPushButton *browse = new QPushButton("Chuno");
    QPushButton *play = new QPushButton("Play");
    QHBoxLayout *row = new QHBoxLayout;
    row->addWidget(edit, 1);
    row->addWidget(browse);
    row->addWidget(play);
    form->addRow(label, row);
    QObject::connect(browse, &QPushButton::clicked, parent, [=]{
        const QString f = QFileDialog::getOpenFileName(parent, "Horn ki awaaz", startDir, "Sound (*.wav)");
        if(!f.isEmpty()) edit->setText(f);
    });
    QObject::connect(play, &QPushButton::clicked, parent, [=]{ playWav(edit->text()); });
    return edit;
}

bool showLocoTuneDialog(const QString &engFile, QWidget *parent){
    const LocoTune::Info info = LocoTune::read(engFile);
    if(info.files.isEmpty()){
        QMessageBox::warning(parent, "Loco Tuning", "Engine file nahi khuli:\n" + engFile);
        return false;
    }
    QDialog dialog(parent);
    dialog.setWindowTitle("Loco Tuning - " + QFileInfo(engFile).fileName());
    dialog.setMinimumWidth(640);
    QFormLayout *form = new QFormLayout(&dialog);

    QDoubleSpinBox speed;
    speed.setRange(0, 400);
    speed.setSuffix(" km/h");
    speed.setValue(info.speedKmph);
    speed.setEnabled(info.speedKmph > 0);
    QSpinBox power, brake;
    for(QSpinBox *box : {&power, &brake}){
        box->setRange(50, 300);
        box->setSuffix(" %");
        box->setValue(100);
    }
    form->addRow("Max speed", &speed);
    form->addRow("Power (100% = abhi jitni)", &power);
    form->addRow("Brake (100% = abhi jitna)", &brake);
    QSpinBox grip;
    grip.setRange(100, 200);
    grip.setSuffix(" %");
    form->addRow("Grip (zyada = wheel slip kam)", &grip);

    const QString soundDir = info.internalSms.isEmpty()
            ? QFileInfo(engFile).path() : QFileInfo(info.internalSms).path();
    static const char *names[3] = {"Horn 1 (Space)", "Horn 2 (B)", "Horn 3 (X)"};
    QLineEdit *in[3], *out[3];
    for(int i = 0; i < 3; ++i){
        const QString now = info.horn[i].isEmpty() ? QString("nahi hai") : info.horn[i];
        form->addRow(new QLabel(QString("<b>%1</b>  (abhi: %2)").arg(names[i], now.toHtmlEscaped())));
        in[i] = wavRow(form, "Andar (cab)", soundDir, &dialog);
        out[i] = wavRow(form, "Bahar (khaali = andar wali)", soundDir, &dialog);
    }

    QComboBox scope;
    scope.addItem("Sirf ye loco");
    scope.addItem("Saare loco jo ye common files use karte hain");
    form->addRow("Kis par lagaye", &scope);

    QDialogButtonBox buttons(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    QPushButton *undo = buttons.addButton("Purana wapas lao", QDialogButtonBox::ResetRole);
    form->addRow(&buttons);

    bool changed = false;
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(undo, &QPushButton::clicked, &dialog, [&]{
        const int n = LocoTune::restore(engFile);
        QMessageBox::information(&dialog, "Loco Tuning", n > 0
                ? QString("%1 file purani wali ho gayi.").arg(n) : QString("Koi backup nahi mila."));
        changed = n > 0;
        if(changed) dialog.accept();
    });
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&]{
        LocoTune::Change c;
        if(speed.isEnabled() && qAbs(speed.value() - info.speedKmph) > 0.05) c.speedKmph = speed.value();
        c.powerPercent = power.value();
        c.brakePercent = brake.value();
        c.gripPercent = grip.value();
        c.onlyThisLoco = scope.currentIndex() == 0;
        for(int i = 0; i < 3; ++i){
            c.hornIn[i] = in[i]->text().trimmed();
            c.hornOut[i] = out[i]->text().trimmed().isEmpty() ? c.hornIn[i] : out[i]->text().trimmed();
        }
        QString message;
        const bool ok = LocoTune::apply(engFile, c, message);
        QMessageBox::information(&dialog, "Loco Tuning", message);
        if(ok){ changed = true; dialog.accept(); }
    });
    dialog.exec();
    return changed;
}
