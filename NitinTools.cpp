// Nitin Consist Editor: Save/Undo/Redo buttons, rake library and bulk edits. GPL 3.0 or later.
#include "ConEditorWindow.h"

#include <QtWidgets>
#include "Activity.h"
#include "ActLib.h"
#include "Consist.h"
#include "ConListWidget.h"
#include "Eng.h"
#include "EngLib.h"
#include "Game.h"
#include "LocoTuneDialog.h"
#include "NitinRake.h"

namespace {

struct History {
    QVector<NitinRake::Unit> now;
    QVector<QVector<NitinRake::Unit>> undo, redo;
};
QHash<Consist*, History> histories;
QHash<Consist*, QString> openedRake;   // consist opened from a rake -> rake name

QVector<NitinRake::Unit> snapshot(const Consist *con){
    QVector<NitinRake::Unit> out;
    for(const Consist::EngItem &e : con->engItems){
        NitinRake::Unit u;
        u.name = e.ename; u.folder = e.epath; u.type = e.type;
        u.flip = e.flip; u.eot = e.eot; u.uid = e.uid;
        out << u;
    }
    return out;
}

// Replaces every unit of the consist with the given list.
void put(Consist *con, const QVector<NitinRake::Unit> &units){
    for(Consist::EngItem &e : con->engItems){
        delete e.txt; delete e.marker; delete e.placeholder; delete e.placeholderSelected;
    }
    con->engItems.clear();
    for(const NitinRake::Unit &u : units){
        Consist::EngItem e;
        e.ename = u.name; e.epath = u.folder; e.type = u.type;
        e.flip = u.flip; e.eot = u.eot; e.uid = u.uid;
        con->engItems.push_back(e);
        if(u.uid >= con->nextWagonUID) con->nextWagonUID = u.uid + 1;
    }
    con->selectedIdx = -1;
    con->refreshEngData();               // finds each .eng/.wag and lays them out
    con->setModified(true);
}

QString rakeDir(){ return Game::root + "/trains/nitin_rakes"; }

}

// Called after every change of the current consist, so that it can be undone.
void ConEditorWindow::nitinTrack(){
    if(currentCon == NULL) return;
    History &h = histories[currentCon];
    const QVector<NitinRake::Unit> now = snapshot(currentCon);
    if(now == h.now) return;
    if(!h.now.isEmpty() || currentCon->isUnSaved()){
        h.undo << h.now;
        if(h.undo.size() > 100) h.undo.removeFirst();
        h.redo.clear();
    }
    h.now = now;
}

void ConEditorWindow::nitinUndo(bool redo){
    if(currentCon == NULL) return;
    History &h = histories[currentCon];
    QVector<QVector<NitinRake::Unit>> &from = redo ? h.redo : h.undo;
    if(from.isEmpty()){
        statusBar()->showMessage(redo ? "Redo ke liye kuch nahi" : "Undo ke liye kuch nahi", 3000);
        return;
    }
    (redo ? h.undo : h.redo) << h.now;
    h.now = from.takeLast();
    Game::currentEngLib = englib;
    put(currentCon, h.now);
    refreshCurrentCon();
}

void ConEditorWindow::nitinDeleteWagons(){
    if(currentCon == NULL){
        QMessageBox::information(this, "Delete all wagons", "Pehle koi consist chuniye.");
        return;
    }
    Game::currentEngLib = englib;
    put(currentCon, NitinRake::enginesOnly(snapshot(currentCon)));
    refreshCurrentCon();
    statusBar()->showMessage("Saare wagon hata diye. Engine wahi hai. Undo se wapas aayenge.", 5000);
}

void ConEditorWindow::nitinSaveRake(){
    if(currentCon == NULL || currentCon->engItems.isEmpty()){
        QMessageBox::information(this, "Save as rake", "Pehle wo consist chuniye jiska rake banana hai.");
        return;
    }
    bool ok = false;
    const QString name = QInputDialog::getText(this, "Save as rake",
            "Rake ka naam (jaise LHB Rajdhani):", QLineEdit::Normal,
            openedRake.value(currentCon), &ok).trimmed();
    if(!ok || name.isEmpty()) return;
    const QString file = NitinRake::fileFor(rakeDir(), name);
    if(QFile::exists(file) && QMessageBox::question(this, "Save as rake",
            "Is naam ka rake pehle se hai. Badal dein?") != QMessageBox::Yes)
        return;
    if(NitinRake::save(file, snapshot(currentCon)))
        statusBar()->showMessage("Rake save ho gaya: " + name, 5000);
    else
        QMessageBox::warning(this, "Save as rake", "Rake save nahi hua:\n" + file);
}

// Opens a saved rake as a new consist, to look at it and edit it.
void ConEditorWindow::nitinOpenRake(){
    if(con1->isActivity()){
        QMessageBox::information(this, "Rake kholo", "Pehle Show mein Consists chuniye.");
        return;
    }
    QStringList names;
    for(const QString &f : QDir(rakeDir()).entryList({"*.rake"}, QDir::Files, QDir::Name))
        names << QFileInfo(f).completeBaseName();
    if(names.isEmpty()){
        QMessageBox::information(this, "Rake kholo", "Koi rake nahi mila. Rake is folder mein rehte hain:\n" + rakeDir());
        return;
    }
    bool ok = false;
    const QString name = QInputDialog::getItem(this, "Rake kholo", "Rake chuniye:", names, 0, false, &ok);
    if(!ok) return;
    QVector<NitinRake::Unit> rake;
    if(!NitinRake::load(NitinRake::fileFor(rakeDir(), name), rake)){
        QMessageBox::warning(this, "Rake kholo", "Rake file nahi khuli.");
        return;
    }
    for(int i = 0; i < rake.size(); i++)
        rake[i].uid = i;
    newConsist();
    if(currentCon == NULL) return;
    openedRake[currentCon] = name;
    put(currentCon, rake);
    cFileNameSelected("NITIN " + name);
    cDisplayNameSelected("NITIN " + name);
    refreshCurrentCon();
    statusBar()->showMessage("Rake khul gaya. Badlaav ke baad Nitin Tools > Save as rake dabaiye.", 10000);
}

void ConEditorWindow::nitinReplaceRake(){
    if(currentCon == NULL){
        QMessageBox::information(this, "Replace with rake",
                "Pehle wo consist chuniye jisko badalna hai (activity ka bhi ho sakta hai).");
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle("Replace with rake");
    dialog.setMinimumSize(420, 420);
    QVBoxLayout layout(&dialog);
    QListWidget list;
    auto fill = [&list]{
        list.clear();
        const QStringList files = QDir(rakeDir()).entryList({"*.rake"}, QDir::Files, QDir::Name);
        for(const QString &f : files) list.addItem(QFileInfo(f).completeBaseName());
        list.setCurrentRow(0);
    };
    fill();
    QCheckBox engines("Engine bhi badlo (rake wala engine lagao)");
    QDialogButtonBox buttons(QDialogButtonBox::Apply | QDialogButtonBox::Cancel);
    QPushButton *remove = buttons.addButton("Rake hatao", QDialogButtonBox::ResetRole);
    layout.addWidget(new QLabel("Apna rake chuniye:"));
    layout.addWidget(&list);
    layout.addWidget(&engines);
    layout.addWidget(&buttons);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons.button(QDialogButtonBox::Apply), &QPushButton::clicked,
                     &dialog, &QDialog::accept);
    QObject::connect(&list, &QListWidget::itemDoubleClicked, &dialog, &QDialog::accept);
    QObject::connect(remove, &QPushButton::clicked, &dialog, [&]{
        if(list.currentItem() == nullptr) return;
        if(QMessageBox::question(&dialog, "Rake hatao", list.currentItem()->text()
                + " ko hata dein?") != QMessageBox::Yes) return;
        QFile::remove(NitinRake::fileFor(rakeDir(), list.currentItem()->text()));
        fill();
    });
    if(dialog.exec() != QDialog::Accepted || list.currentItem() == nullptr) return;

    QVector<NitinRake::Unit> rake;
    if(!NitinRake::load(NitinRake::fileFor(rakeDir(), list.currentItem()->text()), rake)){
        QMessageBox::warning(this, "Replace with rake", "Rake file nahi khuli.");
        return;
    }
    Game::currentEngLib = englib;
    nitinTrack();
    put(currentCon, NitinRake::replace(snapshot(currentCon), rake,
            engines.isChecked(), currentCon->nextWagonUID));
    refreshCurrentCon();
    statusBar()->showMessage("Rake lag gaya. Theek lage to Save dabaiye, warna Undo.", 8000);
}

void ConEditorWindow::setupNitinTools(){
    QMenu *menu = menuBar()->addMenu("&Nitin Tools");
    menu->addAction("Rake kholo (dekho / edit)...", this, [this]{ nitinOpenRake(); });
    menu->addAction("Replace with rake...", this, [this]{ nitinReplaceRake(); });
    menu->addAction("Save as rake...", this, [this]{ nitinSaveRake(); });
    menu->addAction("Delete all wagons", this, [this]{ nitinDeleteWagons(); });
    menu->addSeparator();
    menu->addAction("Loco Tuning (speed, brake, horn, grip)...", this, [this]{
        if(currentEng == NULL){
            QMessageBox::information(this, "Loco Tuning", "Pehle list mein se koi engine chuniye.");
            return;
        }
        if(showLocoTuneDialog(currentEng->path + "/" + currentEng->name, this))
            QMessageBox::information(this, "Loco Tuning", "Naya data dekhne ke liye editor dobara kholiye.");
    });

    // Save, Undo and Redo at the right end of the menu bar.
    QWidget *corner = new QWidget(this);
    QHBoxLayout *row = new QHBoxLayout(corner);
    row->setContentsMargins(0, 0, 8, 0);
    row->setSpacing(4);
    auto button = [row](const QString &text, const QString &tip){
        QToolButton *b = new QToolButton;
        b->setText(text);
        b->setToolTip(tip);
        b->setMinimumWidth(64);
        row->addWidget(b);
        return b;
    };
    QToolButton *saveButton = button("Save", "Ye consist ya activity save karo");
    QToolButton *undoButton = button("Undo", "Ctrl+Z");
    QToolButton *redoButton = button("Redo", "Ctrl+Y");
    QObject::connect(saveButton, &QToolButton::clicked, this, [this]{ save(); });
    QObject::connect(undoButton, &QToolButton::clicked, this, [this]{ nitinUndo(false); });
    QObject::connect(redoButton, &QToolButton::clicked, this, [this]{ nitinUndo(true); });
    QObject::connect(new QShortcut(QKeySequence("Ctrl+Z"), this), &QShortcut::activated,
                     this, [this]{ nitinUndo(false); });
    QObject::connect(new QShortcut(QKeySequence("Ctrl+Y"), this), &QShortcut::activated,
                     this, [this]{ nitinUndo(true); });
    menuBar()->setCornerWidget(corner, Qt::TopRightCorner);
    corner->show();
}
