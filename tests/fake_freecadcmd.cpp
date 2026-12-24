// A stand-in for freecadcmd (core/DrawnPart): it answers job-N.json, beside
// the script it is given, for each N on its input, as FreeCAD would for a file with one dimension,
// VarSet.length, 10 mm. The part it draws is always the file GF_FAKE_STEP
// names; a length not above 0 is refused, as FreeCAD's box refuses it.

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>

#include <cstdio>
#include <iostream>
#include <string>

int main(int argc, char **argv)
{
    if (argc < 2)
        return 1;
    const QDir at = QFileInfo(QString::fromLocal8Bit(argv[1])).absoluteDir();
    QThread::msleep(300);  // its start
    for (std::string line; std::getline(std::cin, line);) {
        const QString number = QString::fromStdString(line).trimmed();
        QFile asked(at.filePath("job-" + number + ".json"));
        if (!asked.open(QIODevice::ReadOnly))
            return 1;
        const QJsonObject job = QJsonDocument::fromJson(asked.readAll()).object();
        QJsonObject answer{{"by", "FreeCAD 0.0.0"}};
        const double length = job["values"].toObject()["VarSet.length"].toDouble();
        if (!job.contains("step"))
            answer["dimensions"] = QJsonArray() << QJsonObject{{"name", "VarSet.length"}, {"value", 10}, {"unit", "mm"}};
        else if (length == 99)
            return 3;  // as a crash ends it
        else if (length <= 0)
            answer["error"] = "Box could not be built with these values: Length of box too small";
        else
            QFile::copy(qEnvironmentVariable("GF_FAKE_STEP"), job["step"].toString());
        QFile out(at.filePath("answer-" + number + ".json"));
        if (!out.open(QIODevice::WriteOnly))
            return 1;
        out.write(QJsonDocument(answer).toJson());
        out.close();
        std::printf("\ngridforge: answered %s\n", qPrintable(number));
        std::fflush(stdout);
    }
    return 0;
}
