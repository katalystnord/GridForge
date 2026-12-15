#pragma once

// The box study (tests/fixtures/studies/box-tension) copied to a folder of
// its own, to be changed by a form's test: groups Back, Side and Bottom
// hold it, Pulled is pulled, Steel part is its solid of steel.

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#ifndef GF_FIXTURES
#error "GF_FIXTURES must point at tests/fixtures"
#endif

struct BoxStudy {
    QTemporaryDir dir;
    QString folder;
    BoxStudy()
    {
        folder = QDir(dir.path()).filePath("box-tension");
        QDir().mkpath(folder);
        // The geometry too: the study is checked as a whole on each edit.
        for (const char *f : {"study.json", "box.step"}) {
            QFile::copy(QString(GF_FIXTURES) + "/studies/box-tension/" + f, folder + "/" + f);
            QFile(folder + "/" + f).setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        }
    }
    QJsonObject study() const
    {
        QFile f(folder + "/study.json");
        if (!f.open(QIODevice::ReadOnly))
            return {};
        return QJsonDocument::fromJson(f.readAll()).object();
    }
    QJsonObject setup() const { return study()["setup"].toObject(); }
};
