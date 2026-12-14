#include <functional>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>
#include <QtQuickTest/quicktest.h>

#include "backend.h"
#include "focusguard.h"
#include "simulatedtransport.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// The first item of that name that is on screen (rows on their way out of a
// list keep their names a moment longer).
QQuickItem *visibleItem(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (!child->isVisible())
            continue;
        if (child->objectName() == name)
            return child;
        if (auto *found = visibleItem(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}


// The backend for a window test never reaches for real hardware: with a
// speaker it talks to the simulated XF1, without one it stays idle, and it
// reads presets from an empty temp folder rather than the user's.
Backend::Options testOptions(bool speaker, const QString &presetDirectory) {
    Backend::Options o;
    o.presetDirectory = presetDirectory;
    o.autoConnect = speaker;
    o.watchDevices = false;
    o.transportFactory = [](const QString &, QObject *parent) -> Transport * { return new SimulatedTransport(parent); };
    return o;
}

// The real window with temp language and theme files, so a test never
// depends on the desktop's; collects every QML warning the engine reports.
struct Window {
    QTemporaryDir dir;
    Translator translator;
    Theme theme;
    Backend backend;
    QQmlApplicationEngine engine;
    QStringList warnings;
    QQuickWindow *window = nullptr;

    explicit Window(QObject *context, const QByteArray &language = "en\n", bool speaker = true)
        : translator((write(dir.path() + "/language", language), dir.path() + "/language")), theme(dir.path()),
          backend(testOptions(speaker, dir.path() + "/presets")) {
        QCoreApplication::installTranslator(&translator);
        QObject::connect(&engine, &QQmlEngine::warnings, context, [this](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        if (engine.rootObjects().isEmpty())
            return;
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        new FocusGuard(window);
        if (!window)
            return;
        static_cast<void>(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        static_cast<void>(QTest::qWaitForWindowActive(window));
    }
    ~Window() { QCoreApplication::removeTranslator(&translator); }
};

} // namespace

class CreativeXf1ForLinuxTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/pl.json", R"({"Save": "Zapisz"})"));
        // No Omarchy pick, and no catalog for any system language.
        Translator translator(dir.path() + "/language", dir.path(), {"fr-FR", "de"});
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheSystemLanguage() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/pl.json", R"({"Save": "Zapisz"})"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));
        // The first system language with a catalog wins, regional over base.
        QCOMPARE(Translator::pickSystemLanguage({"fr-FR", "pl-PL", "pt"}, dir.path()), QString("pl"));
        QCOMPARE(Translator::pickSystemLanguage({"pt_BR.UTF-8"}, dir.path()), QString("pt-BR"));
        QCOMPARE(Translator::pickSystemLanguage({"pt-PT"}, dir.path()), QString("pt"));
        QCOMPARE(Translator::pickSystemLanguage({"en-US", "pl-PL"}, dir.path()), QString("en"));
        QCOMPARE(Translator::pickSystemLanguage({}, dir.path()), QString("en"));

        Translator translator(dir.path() + "/language", dir.path(), {"pl-PL"});
        QCOMPARE(translator.language(), QString("pl"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Zapisz"));
    }

    void omarchyLanguageWinsOverTheSystem() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/pl.json", R"({"Save": "Zapisz"})"));
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        QVERIFY(write(dir.path() + "/language", "da\n"));
        Translator translator(dir.path() + "/language", dir.path(), {"pl-PL"});
        QCOMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QStringLiteral(SOURCE_DIR "/src");
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        QVERIFY(!english.isEmpty());
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QStringLiteral(SOURCE_DIR "/src/i18n");
        const QJsonObject english = readCatalog(folder + "/en.json");
        QVERIFY(!english.isEmpty());
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    // Loads the real window against the stub Backend (in demo mode it reports
    // "connected"), with a temp English language and the default theme.
    void windowLoadsAndAnswersTheKeyboard() {
        Window w(this);
        auto *window = w.window;
        QTRY_COMPARE(w.backend.state(), QString("connected"));

        // The connect card gives way to the interface.
        QTRY_VERIFY(!item(window->contentItem(), "connectCard")->isVisible());
        QVERIFY(item(window->contentItem(), "graph")->isVisible());

        // Key 3 selects band 3, and Up raises its gain by 0.5 dB.
        const double before = w.backend.bands().at(2).toMap().value("gain").toDouble();
        QTest::keyClick(window, Qt::Key_3);
        QTest::keyClick(window, Qt::Key_Up);
        QTRY_COMPARE(w.backend.bands().at(2).toMap().value("gain").toDouble(), before + 0.5);
        // Only the selected band changed.
        QCOMPARE(w.backend.bands().at(0).toMap().value("gain").toDouble(), 3.0);
        QCOMPARE(window->property("selected").toInt(), 2);

        // M toggles mute.
        const bool muted = w.backend.muted();
        QTest::keyClick(window, Qt::Key_M);
        QCOMPARE(w.backend.muted(), !muted);
        // The speaker's echo of the first press may still be on its way.
        QTest::keyClick(window, Qt::Key_M);
        QTRY_COMPARE(w.backend.muted(), muted);

        // D cycles the desktop mode 1 -> 2 -> 4 -> 1.
        // Each step waits out the speaker's echo of the one before, which
        // would otherwise land on the next and turn the cycle back.
        auto settle = [] { QTest::qWait(250); };
        w.backend.setDesktopMode(4);
        settle();
        QTest::keyClick(window, Qt::Key_D);
        QTRY_COMPARE(w.backend.desktopMode(), 1);
        settle();
        QTest::keyClick(window, Qt::Key_D);
        QTRY_COMPARE(w.backend.desktopMode(), 2);
        settle();
        QTest::keyClick(window, Qt::Key_D);
        QTRY_COMPARE(w.backend.desktopMode(), 4);
        settle();

        // Space bypasses the equalizer and brings it back.
        const bool peq = w.backend.peqEnabled();
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_COMPARE(w.backend.peqEnabled(), !peq);
        settle();
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_COMPARE(w.backend.peqEnabled(), peq);

        // ? opens the help, and Escape closes it. A Material popup animates
        // out: `opened` drops at once, `visible` after.
        auto *help = window->findChild<QObject *>("help");
        QVERIFY(help);
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }

    // An edit makes an own preset; its row renames (the field takes the keys
    // from the window's shortcuts) and deletes with an inline confirmation.
    void ownPresetRowRenamesAndDeletes() {
        Window w(this);
        auto *window = w.window;
        QTRY_COMPARE(w.backend.state(), QString("connected"));
        QTest::keyClick(window, Qt::Key_Up);
        QTRY_COMPARE(w.backend.presetName(), QString("My preset"));
        const QString id = w.backend.presetId();

        // Rows are rebuilt when the list changes and their actions are laid
        // out at the next polish, so a click may land on a row on its way
        // out: press the visible button again until its effect shows.
        auto press = [&](const char *name) {
            // Waiting runs the event loop, which may delete a row: look after.
            if (!QQuickTest::qWaitForPolish(window)) return;
            QQuickItem *button = visibleItem(window->contentItem(), name);
            if (!button) return;
            QTest::mouseClick(window, Qt::LeftButton, {}, button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint());
        };
        auto shown = [&](const char *name) { return visibleItem(window->contentItem(), name) != nullptr; };
        auto typing = [&] { return window->property("typing").toBool(); };

        QTRY_VERIFY(typing() || (press("renamePreset"), false));
        // Letters go to the field, not to the shortcuts (Q would quit).
        for (const char ch : QByteArray("Q x")) QTest::keyClick(window, ch);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(w.backend.presetName(), QString("Q x"));
        QTRY_VERIFY(!typing());

        // Escape leaves the name alone.
        QTRY_VERIFY(typing() || (press("renamePreset"), false));
        for (const char ch : QByteArray("zzz")) QTest::keyClick(window, ch);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!typing());
        QCOMPARE(w.backend.presetName(), QString("Q x"));

        // Cancel keeps it, Delete removes it.
        QTRY_VERIFY(shown("cancelDelete") || (press("deletePreset"), false));
        QTRY_VERIFY(!shown("cancelDelete") || (press("cancelDelete"), false));
        QCOMPARE(w.backend.presetId(), id);
        QTRY_VERIFY(shown("confirmDelete") || (press("deletePreset"), false));
        QTRY_VERIFY(w.backend.presetName() == "Custom" || (press("confirmDelete"), false));
        QTRY_COMPARE(w.backend.presetName(), QString("Custom"));
        QVERIFY(QDir(w.dir.path() + "/presets").entryList({"*.json"}).isEmpty());
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }

    // A node follows the mouse for the whole drag: frequency across, gain up.
    void graphNodeDragsWithTheMouse() {
        Window w(this);
        auto *window = w.window;
        QTRY_COMPARE(w.backend.state(), QString("connected"));
        QQuickItem *node = nullptr;
        QTRY_VERIFY((node = visibleItem(window->contentItem(), "node4")));
        QVERIFY(QQuickTest::qWaitForPolish(window));
        const QVariantMap before = w.backend.bands().at(4).toMap();
        QPoint p = node->mapToScene(QPointF(node->width() / 2, node->height() / 2)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, {}, p);
        for (int i = 0; i < 12; ++i) {
            p += QPoint(6, -5);
            QTest::mouseMove(window, p);
        }
        QTest::mouseRelease(window, Qt::LeftButton, {}, p);
        const QVariantMap after = w.backend.bands().at(4).toMap();
        // Twelve steps, not one: well past a single step's change.
        QVERIFY2(after["gain"].toDouble() - before["gain"].toDouble() > 2.0,
                 qPrintable(QString("gain %1 -> %2").arg(before["gain"].toDouble()).arg(after["gain"].toDouble())));
        QVERIFY2(after["frequency"].toDouble() > before["frequency"].toDouble() * 1.3,
                 qPrintable(QString("frequency %1 -> %2").arg(before["frequency"].toDouble()).arg(after["frequency"].toDouble())));
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }

    // A click outside a value field gives the keys back to the window.
    void clickOutsideAFieldReturnsTheKeys() {
        Window w(this);
        auto *window = w.window;
        QTRY_COMPARE(w.backend.state(), QString("connected"));
        QVERIFY(QQuickTest::qWaitForPolish(window));
        QQuickItem *field = visibleItem(window->contentItem(), "gainField");
        QVERIFY(field);
        QTest::mouseClick(window, Qt::LeftButton, {}, field->mapToScene(QPointF(field->width() / 2, field->height() / 2)).toPoint());
        QTRY_VERIFY(window->property("typing").toBool());
        // Clicking the field again keeps it.
        QTest::mouseClick(window, Qt::LeftButton, {}, field->mapToScene(QPointF(field->width() / 2, field->height() / 2)).toPoint());
        QVERIFY(window->property("typing").toBool());
        // The graph takes no focus, but the field lets go.
        QQuickItem *graph = visibleItem(window->contentItem(), "graph");
        QTest::mouseClick(window, Qt::LeftButton, {}, graph->mapToScene(QPointF(graph->width() / 2, graph->height() * 0.8)).toPoint());
        QTRY_VERIFY(!window->property("typing").toBool());
        const int sel = window->property("selected").toInt();
        const double before = w.backend.bands().at(sel).toMap()["gain"].toDouble();
        QTest::keyClick(window, Qt::Key_Up);
        QTRY_COMPARE(w.backend.bands().at(sel).toMap()["gain"].toDouble(), before + 0.5);
        // Enter and Escape in a field, and in the search, give them back too.
        auto click = [&](QQuickItem *i) { QTest::mouseClick(window, Qt::LeftButton, {}, i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint()); };
        for (const auto key : {Qt::Key_Return, Qt::Key_Escape}) {
            click(field);
            QTRY_VERIFY(window->property("typing").toBool());
            QTest::keyClick(window, key);
            QTRY_VERIFY2(!window->property("typing").toBool(), key == Qt::Key_Return ? "field Enter" : "field Escape");
            QTest::keyClick(window, Qt::Key_Slash);
            QTRY_VERIFY(window->property("typing").toBool());
            QTest::keyClick(window, key);
            QTRY_VERIFY2(!window->property("typing").toBool(), key == Qt::Key_Return ? "search Enter" : "search Escape");
        }
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }

    // A click on a preset's name applies it.
    void clickingAPresetAppliesIt() {
        Window w(this);
        auto *window = w.window;
        QTRY_COMPARE(w.backend.state(), QString("connected"));
        // The bundled presets, as a user would have copied them.
        const QDir bundled(QStringLiteral(SOURCE_DIR "/presets"));
        QVERIFY(bundled.exists("Flat.json"));
        QVERIFY(QDir().mkpath(w.dir.path() + "/presets"));
        for (const QString &f : bundled.entryList({"*.json"}))
            QVERIFY(QFile::copy(bundled.filePath(f), w.dir.path() + "/presets/" + f));
        w.backend.reloadPresets();
        QTRY_VERIFY(!w.backend.presets().isEmpty());
        QVERIFY(QQuickTest::qWaitForPolish(window));
        QString target;
        for (const QVariant &v : w.backend.presets()) {
            const QVariantMap p = v.toMap();
            if (p["name"].toString() != w.backend.presetName() && p["bandCount"].toInt() > 0) { target = p["name"].toString(); break; }
        }
        QVERIFY(!target.isEmpty());
        QQuickItem *row = nullptr;
        std::function<QQuickItem *(QQuickItem *)> find = [&](QQuickItem *from) -> QQuickItem * {
            for (auto *c : from->childItems()) {
                if (c->isVisible() && c->property("pid").isValid() && c->property("name").toString() == target) return c;
                if (auto *f = find(c)) return f;
            }
            return nullptr;
        };
        QTRY_VERIFY((row = find(window->contentItem())));
        QTest::mouseClick(window, Qt::LeftButton, {}, row->mapToScene(QPointF(40, row->height() / 2)).toPoint());
        QTRY_COMPARE(w.backend.presetName(), target);
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }

    void windowFollowsTheLanguage() {
        Window w(this, "pl\n");
        QTRY_COMPARE(item(w.window->contentItem(), "presetPanel")->isVisible(), true);
        QVERIFY(w.translator.translate("Main", "Connect", nullptr, -1) == QString("Połącz"));
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }

    void withoutASpeakerTheConnectCardShows() {
        Window w(this, "en\n", false);
        QVERIFY(w.backend.state() != "connected");
        auto *card = item(w.window->contentItem(), "connectCard");
        QVERIFY(card);
        QTRY_VERIFY(card->isVisible());
        QVERIFY(item(w.window->contentItem(), "connectButton"));
        // The interface behind it is inert, so a band key does nothing.
        const double before = w.backend.bands().isEmpty() ? 0 : w.backend.bands().at(2).toMap().value("gain").toDouble();
        QTest::keyClick(w.window, Qt::Key_3);
        QTest::keyClick(w.window, Qt::Key_Up);
        if (!w.backend.bands().isEmpty())
            QCOMPARE(w.backend.bands().at(2).toMap().value("gain").toDouble(), before);
        QVERIFY2(w.warnings.isEmpty(), qPrintable(w.warnings.join('\n')));
    }
};

QTEST_MAIN(CreativeXf1ForLinuxTests)
#include "creative-xf1_tests.moc"
