// A stand-in for freecadcmd (core/DrawnPart): it answers job.json, beside
// the script it is given, as FreeCAD would for a file with one dimension,
// VarSet.length, 10 mm. The part it draws is always the file GF_FAKE_STEP
// names; a length not above 0 is refused, as FreeCAD's box refuses it.

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>

int main(int argc, char **argv)
{
    if (argc < 2)
        return 1;
    const QDir at = QFileInfo(QString::fromLocal8Bit(argv[1])).absoluteDir();
    QFile asked(at.filePath("job.json"));
    if (!asked.open(QIODevice::ReadOnly))
        return 1;
    const QJsonObject job = QJsonDocument::fromJson(asked.readAll()).object();
    QJsonObject answer{{"by", "FreeCAD 0.0.0"}};
    if (!job.contains("step")) {
        QThread::msleep(300);  // as if it had to start
        answer["dimensions"] = QJsonArray() << QJsonObject{{"name", "VarSet.length"}, {"value", 10}, {"unit", "mm"}};
    } else if (job["values"].toObject()["VarSet.length"].toDouble() <= 0) {
        answer["error"] = "Box could not be built with these values: Length of box too small";
    } else {
        QFile::copy(qEnvironmentVariable("GF_FAKE_STEP"), job["step"].toString());
    }
    QFile out(at.filePath("answer.json"));
    if (!out.open(QIODevice::WriteOnly))
        return 1;
    out.write(QJsonDocument(answer).toJson());
    return 0;
}
