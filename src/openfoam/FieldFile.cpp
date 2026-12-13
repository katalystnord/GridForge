#include "openfoam/FieldFile.h"

#include <QFile>

#include <charconv>

namespace gf::openfoam {

namespace {

// The text as tokens: words and numbers, and ( ) { } ; each on its own;
// comments dropped.
struct Tokens {
    std::vector<QByteArray> list;
    size_t at = 0;
    bool done() const { return at >= list.size(); }
    const QByteArray &peek() const
    {
        static const QByteArray none;
        return done() ? none : list[at];
    }
    QByteArray next() { return done() ? QByteArray() : list[at++]; }
};

Tokens tokenize(const QByteArray &text)
{
    Tokens t;
    const qsizetype n = text.size();
    for (qsizetype i = 0; i < n;) {
        const char c = text[i];
        if (c == '/' && i + 1 < n && text[i + 1] == '/') {
            while (i < n && text[i] != '\n')
                ++i;
        } else if (c == '/' && i + 1 < n && text[i + 1] == '*') {
            const qsizetype end = text.indexOf("*/", i + 2);
            i = end < 0 ? n : end + 2;
        } else if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            ++i;
        } else if (c == '(' || c == ')' || c == '{' || c == '}' || c == ';') {
            t.list.push_back(QByteArray(1, c));
            ++i;
        } else if (c == '"') {
            const qsizetype end = text.indexOf('"', i + 1);
            const qsizetype stop = end < 0 ? n : end + 1;
            t.list.push_back(text.mid(i, stop - i));
            i = stop;
        } else {
            qsizetype j = i;
            while (j < n && !QByteArray(" \t\n\r(){};").contains(text[j]))
                ++j;
            t.list.push_back(text.mid(i, j - i));
            i = j;
        }
    }
    return t;
}

bool number(const QByteArray &token, double *x)
{
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
    const char *b = token.constData(), *e = b + token.size();
    const auto r = std::from_chars(b, e, *x);
    return r.ec == std::errc() && r.ptr == e;
#else
    // Xcode's libc++ reads no double with from_chars; Qt's reading is
    // the C locale's as well, whole token or nothing.
    bool ok = false;
    *x = token.toDouble(&ok);
    return ok && !token.isEmpty() && !QChar(token.front()).isSpace() && !QChar(token.back()).isSpace();
#endif
}

// One value of `components` numbers: a number, or "( ... )".
bool tuple(Tokens &t, int components, std::vector<double> &into)
{
    double x = 0;
    if (components == 1)
        return number(t.next(), &x) && (into.push_back(x), true);
    if (t.next() != "(")
        return false;
    for (int k = 0; k < components; ++k) {
        if (!number(t.next(), &x))
            return false;
        into.push_back(x);
    }
    return t.next() == ")";
}

// "uniform X" or "nonuniform List<T> N ( ... )", up to its ";".
bool values(Tokens &t, int components, FieldValues *out, QString *why)
{
    const QByteArray kind = t.next();
    if (kind == "uniform") {
        out->uniform = true;
        if (!tuple(t, components, out->data)) {
            *why = "a uniform value that is not a value";
            return false;
        }
    } else if (kind == "nonuniform") {
        out->uniform = false;
        const QByteArray list = t.next();
        if (!list.startsWith("List<")) {
            *why = "a nonuniform value that is not a List";
            return false;
        }
        double count = 0;
        if (!number(t.next(), &count) || count < 0) {
            *why = "a List without its length";
            return false;
        }
        if (t.next() != "(") {
            *why = "a List without its (";
            return false;
        }
        out->data.reserve(size_t(count) * size_t(components));
        for (size_t k = 0; k < size_t(count); ++k)
            if (!tuple(t, components, out->data)) {
                *why = QString("a List of %1 that breaks off at %2").arg(size_t(count)).arg(k);
                return false;
            }
        if (t.next() != ")") {
            *why = QString("a List longer than its length, %1").arg(size_t(count));
            return false;
        }
    } else {
        *why = "a value neither uniform nor nonuniform: " + QString::fromUtf8(kind);
        return false;
    }
    if (t.next() != ";") {
        *why = "a value without its ;";
        return false;
    }
    return true;
}

// Skips an entry's value up to its ";", or a dictionary to its "}".
void skip(Tokens &t)
{
    int depth = 0;
    while (!t.done()) {
        const QByteArray s = t.next();
        if (s == "{" || s == "(")
            ++depth;
        else if (s == "}" || s == ")")
            --depth;
        if (depth <= 0 && (s == ";" || s == "}"))
            return;
    }
}

} // namespace

FieldFile parseField(const QByteArray &text)
{
    FieldFile f;
    Tokens t = tokenize(text);
    auto fail = [&](const QString &why) {
        f.error = why;
        return f;
    };
    // The header: FoamFile { ... class X; ... }
    if (t.next() != "FoamFile" || t.next() != "{")
        return fail("no FoamFile header");
    while (!t.done() && t.peek() != "}") {
        const QByteArray key = t.next();
        if (key == "class") {
            f.cls = QString::fromUtf8(t.next());
            if (t.next() != ";")
                return fail("a class without its ;");
        } else
            skip(t);
    }
    t.next();
    f.components = f.cls == "volScalarField"         ? 1
                 : f.cls == "volVectorField"         ? 3
                 : f.cls == "volSymmTensorField"     ? 6
                                                     : 0;
    if (f.components == 0)
        return fail("a field of class " + (f.cls.isEmpty() ? QString("none") : f.cls)
                    + "; read are volScalarField, volVectorField and volSymmTensorField");
    QString why;
    bool internal = false;
    while (!t.done()) {
        const QByteArray key = t.next();
        if (key == "internalField") {
            if (!values(t, f.components, &f.internal, &why))
                return fail("internalField: " + why);
            internal = true;
        } else if (key == "boundaryField") {
            if (t.next() != "{")
                return fail("boundaryField without its {");
            while (!t.done() && t.peek() != "}") {
                const QString patch = QString::fromUtf8(t.next());
                if (t.next() != "{")
                    return fail("patch " + patch + " without its {");
                while (!t.done() && t.peek() != "}") {
                    const QByteArray entry = t.next();
                    if (entry == "value") {
                        FieldValues v;
                        if (!values(t, f.components, &v, &why))
                            return fail("patch " + patch + ": " + why);
                        f.patches[patch] = std::move(v);
                    } else
                        skip(t);
                }
                t.next();
            }
            t.next();
        } else if (key != ";")
            skip(t);
    }
    if (!internal)
        return fail("no internalField");
    return f;
}

FieldFile readField(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        FieldFile f;
        f.error = "cannot read " + path;
        return f;
    }
    FieldFile f = parseField(file.readAll());
    if (!f.ok())
        f.error = path + ": " + f.error;
    return f;
}

} // namespace gf::openfoam
