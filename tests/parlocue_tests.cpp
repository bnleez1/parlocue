#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "filepicker.h"
#include "theme.h"
#include "translator.h"

class FakeFilePicker : public FilePicker {
public:
    QString nextOpenPath;
    QString nextSavePath;
    QString nextDirPath;

    void openFile(const QString &, const QList<FileFilter> &, Callback cb) override {
        if (cb) cb(nextOpenPath);
    }
    void saveFile(const QString &, const QString &, const QList<FileFilter> &, Callback cb) override {
        if (cb) cb(nextSavePath);
    }
    void openDirectory(const QString &, Callback cb) override {
        if (cb) cb(nextDirPath);
    }
};

class ParloCueTests : public QObject {
    Q_OBJECT

private slots:
    void parseMultiSpeakerDialogueAndPauseTags()
    {
        QTemporaryDir cacheDir;
        FakeFilePicker picker;
        Backend backend(&picker, cacheDir.path(), "/nonexistent/python");

        const QString script =
            "Narrator: Listen to a conversation between a student and an advisor.\n"
            "[pause 1.5s]\n"
            "Student: Hi! Do you have a minute?\n"
            "Man: Sure, come on in.\n"
            "Woman: Thanks so much!\n";

        const QVariantMap preview = backend.parseScriptPreview(script, true);
        QCOMPARE(preview.value("lineCount").toInt(), 4);
        QCOMPARE(preview.value("speakerCount").toInt(), 4);

        backend.importScriptText(script, true, {}, true);
        QCOMPARE(backend.lineCount(), 4);
        QCOMPARE(backend.speakerModel()->rowCount(), 4 + Backend::kExtraRandomizedSpeakers);
        QCOMPARE(backend.lineModel()->items().at(0).pauseMs, 1500);
        QCOMPARE(backend.lineModel()->items().at(1).text, QString("Hi! Do you have a minute?"));
    }

    void parseSingleSpeakerLectureParagraphs()
    {
        QTemporaryDir cacheDir;
        FakeFilePicker picker;
        Backend backend(&picker, cacheDir.path(), "/nonexistent/python");

        const QString lecture =
            "Today we are going to examine how glaciers shape mountain valleys.\n"
            "Let us begin with accumulation zones.\n\n"
            "As snow compresses over centuries, it forms dense glacial ice.\n";

        backend.importScriptText(lecture, false, {}, true);
        QCOMPARE(backend.lineCount(), 2);
        QCOMPARE(backend.speakerModel()->rowCount(), 1 + Backend::kExtraRandomizedSpeakers);
        QVERIFY(backend.wordCount() >= 20);
    }

    void stripFormattingSymbolsOnScriptImport()
    {
        QCOMPARE(Backend::cleanScriptText("* Ah, good question."), QString("Ah, good question."));
        QCOMPARE(Backend::cleanScriptText("**Bold**, *italic*, and ***both***!"),
                 QString("Bold, italic, and both!"));
        QCOMPARE(Backend::cleanScriptText(
                     "### Section 1\n"
                     "> - **Item:** `check` ~~old~~ _note_ ^2\n"
                     "---\n"
                     "• Step 1 -> Step 2 | #grammar 😊\n"
                     "It's $19.99 (15% off) — well-known, item #1!"),
                 QString("Section 1\n"
                         "Item: check old note 2\n"
                         "Step 1 Step 2 grammar\n"
                         "It's $19.99 (15% off) — well-known, item #1!"));

        QTemporaryDir cacheDir;
        FakeFilePicker picker;
        Backend backend(&picker, cacheDir.path(), "/nonexistent/python");

        const QString dirtyScript =
            "* **Student:** * Ah, good question.\n"
            "[pause 1.5s]\n"
            "- **Advisor:** Check [the syllabus](https://example.com/syllabus) #homework 😊.\n"
            "---\n"
            "> * Thanks!\n";

        backend.importScriptText(dirtyScript, true, {}, true, false, true);
        QCOMPARE(backend.lineCount(), 3);
        QCOMPARE(backend.speakerModel()->rowCount(), 2 + Backend::kExtraRandomizedSpeakers); // Student + Advisor + 10 pool voices
        QCOMPARE(backend.lineModel()->items().at(0).text, QString("Ah, good question."));
        QCOMPARE(backend.lineModel()->items().at(0).pauseMs, 1500);
        QCOMPARE(backend.lineModel()->items().at(1).text, QString("Check the syllabus homework."));
        QCOMPARE(backend.lineModel()->items().at(2).text, QString("Thanks!"));

        // When disabled, raw formatting symbols remain intact.
        backend.importScriptText("* Ah, good question.", false, {}, true, false, false);
        QCOMPARE(backend.lineCount(), 1);
        QCOMPARE(backend.lineModel()->items().at(0).text, QString("* Ah, good question."));
    }

    void randomizeVoicesAcrossDialectsAndImport()
    {
        QTemporaryDir cacheDir;
        FakeFilePicker picker;
        Backend backend(&picker, cacheDir.path(), "/nonexistent/python");

        const QString script =
            "Narrator: Welcome.\n"
            "Man: Hello from the first speaker.\n"
            "Woman: Hello from the second speaker.\n"
            "Guest: Hello from the third speaker.\n";

        backend.importScriptText(script, true, {}, true, true);
        QCOMPARE(backend.speakerModel()->rowCount(), 4 + Backend::kExtraRandomizedSpeakers);

        QSet<QString> initialVoices;
        QSet<QString> initialLocales;
        const auto &speakers = backend.speakerModel()->items();
        int scriptSpeakers = 0;
        for (const auto &sp : speakers) {
            QVERIFY(sp.voice.startsWith("en-"));
            if (!sp.isAutoPool) {
                ++scriptSpeakers;
                initialVoices.insert(sp.voice);
                initialLocales.insert(sp.voice.section('-', 0, 1));
            }
        }
        // 4 script speakers should get 4 distinct voices across all 4 built-in English locales.
        QCOMPARE(scriptSpeakers, 4);
        QCOMPARE(initialVoices.size(), 4);
        QCOMPARE(initialLocales.size(), 4);

        // Gender hints should be respected for Man / Woman.
        QString manVoice;
        QString womanVoice;
        for (const auto &sp : speakers) {
            if (sp.name == "Man") manVoice = sp.voice;
            if (sp.name == "Woman") womanVoice = sp.voice;
        }
        for (const auto &v : backend.voiceModel()->allVoices()) {
            if (v.shortName == manVoice) QCOMPARE(v.gender, QString("Male"));
            if (v.shortName == womanVoice) QCOMPARE(v.gender, QString("Female"));
        }

        // Randomizing all speakers updates voices and supports undo.
        const QString firstBefore = speakers.first().voice;
        backend.randomizeSpeakerVoices();
        const auto &after = backend.speakerModel()->items();
        QSet<QString> rerolledVoices;
        for (const auto &sp : after)
            rerolledVoices.insert(sp.voice);
        QCOMPARE(rerolledVoices.size(), 4 + Backend::kExtraRandomizedSpeakers);
        QVERIFY(after.first().voice != firstBefore);

        backend.undo();
        QCOMPARE(backend.speakerModel()->items().first().voice, firstBefore);
    }

    void undoRedoAndProjectSaveLoad()
    {
        QTemporaryDir cacheDir;
        QTemporaryDir projectDir;
        FakeFilePicker picker;
        Backend backend(&picker, cacheDir.path(), "/nonexistent/python");

        backend.setLineText(0, "First sentence.");
        backend.addLine(0, {}, "Second sentence.");
        QCOMPARE(backend.lineCount(), 2);

        backend.undo();
        QCOMPARE(backend.lineCount(), 1);
        backend.redo();
        QCOMPARE(backend.lineCount(), 2);

        const QString projectPath = projectDir.filePath("lesson1.parlocue");
        QVERIFY(backend.saveToFile(projectPath));
        QCOMPARE(backend.dirty(), false);

        Backend reloaded(&picker, cacheDir.path(), "/nonexistent/python");
        QVERIFY(reloaded.loadFromFile(projectPath));
        QCOMPARE(reloaded.lineCount(), 2);
        QCOMPARE(reloaded.lineModel()->items().at(1).text, QString("Second sentence."));

        // Legacy .recite project files remain readable.
        const QString legacyPath = projectDir.filePath("legacy.recite");
        QVERIFY(QFile::copy(projectPath, legacyPath));
        Backend legacyReloaded(&picker, cacheDir.path(), "/nonexistent/python");
        QVERIFY(legacyReloaded.loadFromFile(legacyPath));
        QCOMPARE(legacyReloaded.lineCount(), 2);
    }

    void pureFormattingAndFilterScript()
    {
        QCOMPARE(Backend::formatRate(0), QString("+0%"));
        QCOMPARE(Backend::formatRate(-15), QString("-15%"));
        QCOMPARE(Backend::formatRate(25), QString("+25%"));
        QCOMPARE(Backend::formatPitch(-10), QString("-10Hz"));
        QCOMPARE(Backend::formatPitch(8), QString("+8Hz"));
        QCOMPARE(Backend::sanitizeFilePart("Dr. Smith / Lab!"), QString("Dr_Smith_Lab"));

        const QString k1 = Backend::clipCacheKey("Hello", "en-US-JennyNeural", 0, 0);
        const QString k2 = Backend::clipCacheKey("Hello", "en-US-JennyNeural", -15, 0);
        QVERIFY(k1 != k2);

        const QString filter = Backend::buildFfmpegFilterScript({600, 1000}, true);
        QVERIFY(filter.contains("apad=pad_dur=0.600"));
        QVERIFY(filter.contains("concat=n=2:v=0:a=1"));
        QVERIFY(filter.contains("loudnorm=I=-14:"));
    }

    void endToEndFakeTtsExportCombinedAndClips()
    {
        const QString ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpeg.isEmpty())
            QSKIP("ffmpeg not installed");

        QTemporaryDir tmp;
        // Create a fake python executable that handles `check` and `synthesize`
        // by generating a valid 0.3s MP3 with ffmpeg.
        const QString fakePython = tmp.filePath("fake_tts.sh");
        const QByteArray script =
            "#!/bin/sh\n"
            "cmd=\"$2\"\n"
            "if [ \"$cmd\" = \"check\" ]; then\n"
            "  echo '{\"ok\":true,\"version\":\"test\"}'\n"
            "  exit 0\n"
            "fi\n"
            "if [ \"$cmd\" = \"synthesize\" ]; then\n"
            "  out=\"\"\n"
            "  while [ $# -gt 0 ]; do\n"
            "    if [ \"$1\" = \"--out\" ]; then out=\"$2\"; fi\n"
            "    shift\n"
            "  done\n"
            "  ffmpeg -loglevel error -f lavfi -i \"sine=frequency=440:duration=0.3\" -c:a libmp3lame -y \"$out\"\n"
            "  exit $?\n"
            "fi\n"
            "exit 1\n";
        write(fakePython, script);
        QVERIFY(QFile::setPermissions(fakePython, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));

        FakeFilePicker picker;
        Backend backend(&picker, tmp.filePath("cache"), fakePython);
        QVERIFY(backend.ttsAvailable());
        QVERIFY(backend.ffmpegAvailable());

        backend.importScriptText("Student: Hello.\n[pause 0.5s]\nAdvisor: Welcome.", true, {}, true);
        QCOMPARE(backend.lineCount(), 2);

        const QString outMp3 = tmp.filePath("combined.mp3");
        QString err;
        QVERIFY2(backend.exportCombinedSync(outMp3, 192, false, &err), qPrintable(err));
        QVERIFY(QFileInfo::exists(outMp3));
        QVERIFY(QFileInfo(outMp3).size() > 1000);

        const QString clipsDir = tmp.filePath("clips_out");
        QVERIFY2(backend.exportClipsSync(clipsDir, 192, &err), qPrintable(err));
        QVERIFY(QFileInfo::exists(clipsDir + "/001_Student.mp3"));
        QVERIFY(QFileInfo::exists(clipsDir + "/002_Advisor.mp3"));
    }

    void themeFallsBack()
    {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QString("black"));
    }

    void themeReadsAccent()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("theme");
        write(dir.path() + "/theme/colors.toml", "accent = \"#112233\"\n");

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#112233"));
        QCOMPARE(theme.accentForeground(), QString("white"));
    }

    void themeReadsFullRistrettoPalette()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("theme");
        write(dir.path() + "/theme/colors.toml",
              "mode = \"dark\"\n"
              "accent = \"#f38d70\"\n"
              "background = \"#2c2525\"\n");

        const QString modeFile = dir.filePath("theme_mode");
        Theme theme(dir.path(), nullptr, {}, modeFile);
        QCOMPARE(theme.accent(), QString("#f38d70"));
        QCOMPARE(theme.accentForeground(), QString("black"));
        // Default "auto" follows Omarchy's mode = "dark".
        QCOMPARE(theme.themeMode(), QString("auto"));
        QCOMPARE(theme.isDark(), true);
        QCOMPARE(theme.bgMid(), QColor("#2c2525"));
        QCOMPARE(theme.textPrimary(), QColor("#F5EFEA"));

        // Cycling to "light" switches to warm latte palette and persists.
        theme.cycleThemeMode();
        QCOMPARE(theme.themeMode(), QString("light"));
        QCOMPARE(theme.isDark(), false);
        QCOMPARE(theme.bgTop(), QColor("#F5EFEA"));
        QCOMPARE(theme.bgMid(), QColor("#E8DFDA"));
        QCOMPARE(theme.bgBottom(), QColor("#DAD0C9"));
        QCOMPARE(theme.textPrimary(), QColor("#1E1717"));
        QCOMPARE(theme.accentControlForeground(), QColor("#FFFFFF"));
        // Bright peach accent is darkened on light surfaces for button & text contrast.
        QVERIFY(theme.accentControl().lightnessF() < QColor("#f38d70").lightnessF());
        QVERIFY(theme.accentText().lightnessF() < QColor("#f38d70").lightnessF());

        // Reloading Theme reads the persisted modeFile.
        Theme reloaded(dir.path(), nullptr, {}, modeFile);
        QCOMPARE(reloaded.themeMode(), QString("light"));
        QCOMPARE(reloaded.isDark(), false);

        // Cycling to "dark" forces dark mode, then back to "auto".
        reloaded.cycleThemeMode();
        QCOMPARE(reloaded.themeMode(), QString("dark"));
        QCOMPARE(reloaded.isDark(), true);
        reloaded.cycleThemeMode();
        QCOMPARE(reloaded.themeMode(), QString("auto"));
    }

    void themeFollowsHyprlandRounding()
    {
        QTemporaryDir dir;
        const QString response = dir.filePath("response.json");
        const QString command = dir.filePath("hyprctl");
        write(command, "#!/bin/sh\ncat '" + response.toUtf8() + "'\n");
        QVERIFY(QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        write(response, "{\"int\":0}");

        Theme theme(dir.path(), nullptr, command);
        QCOMPARE(theme.radius(), 0);
        write(response, "{\"int\":6}");
        QTRY_COMPARE(theme.radius(), 6);
    }

    void translatorFallsBackToEnglish()
    {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile()
    {
        QTemporaryDir dir;
        write(dir.path() + "/language", "pt-BR\n");
        write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})");
        write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})");

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorPicksPluralForms()
    {
        QTemporaryDir dir;
        write(dir.path() + "/language", "ru\n");
        write(dir.path() + "/en.json", R"({"%n lines": {"one": "%n line", "other": "%n lines"}})");
        write(dir.path() + "/ru.json", R"({"%n lines": {"one": "%n строка", "few": "%n строки", "many": "%n строк", "other": "%n строки"}})");

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n lines", nullptr, 21), QString("%n строка"));
        QCOMPARE(translator.translate("Main", "%n lines", nullptr, 22), QString("%n строки"));
        QCOMPARE(translator.translate("Main", "%n lines", nullptr, 25), QString("%n строк"));
        QCOMPARE(Translator::pluralCategory("ar", 11), QString("many"));
        QCOMPARE(Translator::pluralCategory("ja", 1), QString("other"));
    }

    void importWordDocxAndErrorHandling()
    {
        QTemporaryDir dir;
        QTemporaryDir cacheDir;
        FakeFilePicker picker;
        Backend backend(&picker, cacheDir.path(), "/nonexistent/python");

        const QString docxPath = dir.filePath("dialogue.docx");
        const QString py = QStandardPaths::findExecutable("python3");
        QVERIFY(!py.isEmpty());

        QProcess zipProc;
        zipProc.start(py, {
            "-c",
            "import sys, zipfile; "
            "xml = '<?xml version=\"1.0\" encoding=\"UTF-8\"?>'"
            "'<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">'"
            "'<w:body>'"
            "'<w:p><w:r><w:t>Narrator: Welcome to the course.</w:t></w:r></w:p>'"
            "'<w:p><w:r><w:t>Student: Thanks!</w:t></w:r></w:p>'"
            "'</w:body></w:document>'; "
            "zf = zipfile.ZipFile(sys.argv[1], 'w'); "
            "zf.writestr('word/document.xml', xml); "
            "zf.close()",
            docxPath
        });
        QVERIFY(zipProc.waitForFinished(10000));
        QCOMPARE(zipProc.exitCode(), 0);

        QSignalSpy extractedSpy(&backend, &Backend::documentTextExtracted);
        picker.nextOpenPath = docxPath;
        backend.importDocumentDialog();

        QCOMPARE(extractedSpy.count(), 1);
        const QString extracted = extractedSpy.at(0).at(0).toString();
        QVERIFY(extracted.contains("Narrator: Welcome to the course."));
        QVERIFY(extracted.contains("Student: Thanks!"));
        QCOMPARE(extractedSpy.at(0).at(1).toString(), QString("dialogue"));

        const QVariantMap preview = backend.parseScriptPreview(extracted, true);
        QCOMPARE(preview.value("lineCount").toInt(), 2);
        QCOMPARE(preview.value("speakerCount").toInt(), 2);

        QString textOut;
        QString errOut;
        QVERIFY(!backend.extractDocumentText(dir.filePath("missing.docx"), &textOut, &errOut));
        QVERIFY(!errOut.isEmpty());

        const QString badExt = dir.filePath("notes.xyz");
        write(badExt, "hello");
        errOut.clear();
        QVERIFY(!backend.extractDocumentText(badExt, &textOut, &errOut));
        QVERIFY(errOut.contains("Unsupported"));
    }

    void importMultiLectureDocxAssignsDistinctVoices()
    {
        QTemporaryDir dir;
        QTemporaryDir cacheDir;
        FakeFilePicker picker;
        Backend backend(&picker, cacheDir.path(), "/nonexistent/python");

        const QString docxPath = dir.filePath("lectures.docx");
        const QString py = QStandardPaths::findExecutable("python3");
        QVERIFY(!py.isEmpty());

        QProcess zipProc;
        zipProc.start(py, {
            "-c",
            "import sys, zipfile; "
            "styles = '<?xml version=\"1.0\" encoding=\"UTF-8\"?>'"
            "'<w:styles xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">'"
            "'<w:style w:type=\"paragraph\" w:styleId=\"CustomTitle\"><w:name w:val=\"Title\"/></w:style>'"
            "'<w:style w:type=\"paragraph\" w:styleId=\"H1\"><w:name w:val=\"heading 1\"/></w:style>'"
            "'</w:styles>'; "
            "xml = '<?xml version=\"1.0\" encoding=\"UTF-8\"?>'"
            "'<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">'"
            "'<w:body>'"
            "'<w:p><w:pPr><w:pStyle w:val=\"CustomTitle\"/></w:pPr><w:r><w:t>Listening Set</w:t></w:r></w:p>'"
            "'<w:p><w:pPr><w:pStyle w:val=\"H1\"/></w:pPr><w:r><w:t>Circadian Rhythms and the Suprachiasmatic Nucleus</w:t></w:r></w:p>'"
            "'<w:p><w:r><w:t>Good morning, everyone. Let us begin.</w:t></w:r></w:p>'"
            "'<w:p><w:pPr><w:pStyle w:val=\"Heading1\"/></w:pPr><w:r><w:t>Detecting Exoplanets: Radial Velocity and Transit Photometry</w:t></w:r></w:p>'"
            "'<w:p><w:r><w:t>Imagine looking at a distant star.</w:t></w:r></w:p>'"
            "'<w:p><w:pPr><w:pStyle w:val=\"Heading2\"/></w:pPr><w:r><w:t>Plate Tectonics and Subduction</w:t></w:r></w:p>'"
            "'<w:p><w:r><w:t>Earth crust moves slowly over time.</w:t></w:r></w:p>'"
            "'</w:body></w:document>'; "
            "zf = zipfile.ZipFile(sys.argv[1], 'w'); "
            "zf.writestr('word/styles.xml', styles); "
            "zf.writestr('word/document.xml', xml); "
            "zf.close()",
            docxPath
        });
        QVERIFY(zipProc.waitForFinished(10000));
        QCOMPARE(zipProc.exitCode(), 0);

        QString extracted;
        QString err;
        QVERIFY(backend.extractDocumentText(docxPath, &extracted, &err));

        const QVariantMap preview = backend.parseScriptPreview(extracted, true, {}, true);
        QCOMPARE(preview.value("speakerCount").toInt(), 3);
        QCOMPARE(preview.value("speakers").toStringList(),
                 QStringList({"Lecture 1", "Lecture 2", "Lecture 3"}));
        QCOMPARE(preview.value("lineCount").toInt(), 7);

        backend.importScriptText(extracted, true, {}, true, true, true);
        QCOMPARE(backend.lineCount(), 7);
        // Full colon-containing heading must stay intact and not become a speaker name.
        QCOMPARE(backend.lineModel()->items().at(3).text,
                 QString("Detecting Exoplanets: Radial Velocity and Transit Photometry"));

        const QString sp1 = backend.lineModel()->items().at(2).speakerId;
        const QString sp2 = backend.lineModel()->items().at(4).speakerId;
        const QString sp3 = backend.lineModel()->items().at(6).speakerId;
        QVERIFY(sp1 != sp2 && sp2 != sp3 && sp1 != sp3);

        QSet<QString> lectureVoices;
        for (const auto &sp : backend.speakerModel()->items()) {
            if (sp.id == sp1 || sp.id == sp2 || sp.id == sp3)
                lectureVoices.insert(sp.voice);
        }
        QCOMPARE(lectureVoices.size(), 3);

        // Single-heading script should keep the fallback speaker instead of creating Lecture 1.
        Backend freshBackend(&picker, cacheDir.path(), "/nonexistent/python");
        const QVariantMap singlePreview = freshBackend.parseScriptPreview("# Only One Lecture\nBody text here.", true, {}, true);
        QCOMPARE(singlePreview.value("speakerCount").toInt(), 1);
        QCOMPARE(singlePreview.value("speakers").toStringList(), QStringList({"Narrator"}));
    }

    void randomizeVoicesRespectsNamesAndRolesGender()
    {
        QTemporaryDir cacheDir;
        FakeFilePicker picker;
        Backend backend(&picker, cacheDir.path(), "/nonexistent/python");

        const QString script =
            "Waitress: Welcome!\n"
            "Grandpa: Thank you.\n"
            "Lucas: I want waffles.\n"
            "Chloe: Tea please.\n"
            "Daniel: Coffee please.\n"
            "Mia: Apple juice!\n";

        backend.importScriptText(script, true, {}, true, true);
        QCOMPARE(backend.speakerModel()->rowCount(), 6 + Backend::kExtraRandomizedSpeakers);

        auto genderFor = [&](const QString &shortName) -> QString {
            for (const auto &v : backend.voiceModel()->allVoices()) {
                if (v.shortName == shortName)
                    return v.gender;
            }
            return {};
        };

        for (const auto &sp : backend.speakerModel()->items()) {
            const QString g = genderFor(sp.voice);
            if (sp.name == "Grandpa" || sp.name == "Lucas" || sp.name == "Daniel")
                QCOMPARE(g, QString("Male"));
            if (sp.name == "Waitress" || sp.name == "Chloe" || sp.name == "Mia")
                QCOMPARE(g, QString("Female"));
        }
    }

    void extraRandomizedSpeakersOnOpenLoadAndAssign()
    {
        QTemporaryDir cacheDir;
        QTemporaryDir projectDir;
        FakeFilePicker picker;
        Backend backend(&picker, cacheDir.path(), "/nonexistent/python");

        // Fresh project starts with 1 main-column speaker (Narrator) + 10 randomized extras.
        QCOMPARE(backend.dirty(), false);
        QCOMPARE(backend.speakerModel()->rowCount(), 1 + Backend::kExtraRandomizedSpeakers);

        QSet<QString> firstExtraNames;
        QSet<QString> allInitialVoices;
        for (int i = 0; i < backend.speakerModel()->items().size(); ++i) {
            const auto &sp = backend.speakerModel()->items().at(i);
            QVERIFY(sp.voice.startsWith("en-"));
            allInitialVoices.insert(sp.voice);
            if (i == 0) {
                QCOMPARE(sp.isAutoPool, false);
            } else {
                QCOMPARE(sp.isAutoPool, true);
                firstExtraNames.insert(sp.name);
            }
        }
        QCOMPARE(firstExtraNames.size(), Backend::kExtraRandomizedSpeakers);
        QCOMPARE(allInitialVoices.size(), 1 + Backend::kExtraRandomizedSpeakers);

        // Re-opening/creating a fresh project generates a different randomized set of names.
        bool sawDifferentSet = false;
        for (int attempt = 0; attempt < 8 && !sawDifferentSet; ++attempt) {
            backend.newProject();
            QSet<QString> nextExtraNames;
            for (const auto &sp : backend.speakerModel()->items()) {
                if (sp.isAutoPool)
                    nextExtraNames.insert(sp.name);
            }
            if (nextExtraNames != firstExtraNames)
                sawDifferentSet = true;
        }
        QVERIFY(sawDifferentSet);

        // Assigning one of the extra speakers to a new line promotes it and keeps +10 extras.
        backend.addLine(0, {}, "Second line.");
        const QString chosenExtraId = backend.speakerModel()->items().at(1).id;
        backend.setLineSpeaker(1, chosenExtraId);
        QCOMPARE(backend.speakerModel()->rowCount(), 2 + Backend::kExtraRandomizedSpeakers);
        QCOMPARE(backend.speakerModel()->items().at(1).isAutoPool, false);

        // Loading a .parlocue file with 5 active speakers and 0 extras adds 10 extras (total 15).
        const QString fiveSpeakerPath = projectDir.filePath("five_lectures.parlocue");
        const QByteArray fiveSpeakerJson = R"({
            "version": 1,
            "title": "Five Lectures",
            "defaultPauseMs": 600,
            "speakers": [
                {"id": "s1", "name": "Lecture 1", "voice": "en-US-JennyNeural", "rate": 0, "pitch": 0, "defaultPauseMs": 600, "color": "#4ECDC4"},
                {"id": "s2", "name": "Lecture 2", "voice": "en-GB-RyanNeural", "rate": 0, "pitch": 0, "defaultPauseMs": 600, "color": "#FFD60A"},
                {"id": "s3", "name": "Lecture 3", "voice": "en-AU-NatashaNeural", "rate": 0, "pitch": 0, "defaultPauseMs": 600, "color": "#FF6B6B"},
                {"id": "s4", "name": "Lecture 4", "voice": "en-CA-LiamNeural", "rate": 0, "pitch": 0, "defaultPauseMs": 600, "color": "#A78BFA"},
                {"id": "s5", "name": "Lecture 5", "voice": "en-US-GuyNeural", "rate": 0, "pitch": 0, "defaultPauseMs": 600, "color": "#34D399"}
            ],
            "lines": [
                {"id": "l1", "speakerId": "s1", "text": "Lecture 1", "pauseMs": 5000},
                {"id": "l2", "speakerId": "s2", "text": "Lecture 2", "pauseMs": 5000},
                {"id": "l3", "speakerId": "s3", "text": "Lecture 3", "pauseMs": 5000},
                {"id": "l4", "speakerId": "s4", "text": "Lecture 4", "pauseMs": 5000},
                {"id": "l5", "speakerId": "s5", "text": "Lecture 5", "pauseMs": 5000}
            ]
        })";
        write(fiveSpeakerPath, fiveSpeakerJson);

        QVERIFY(backend.loadFromFile(fiveSpeakerPath));
        QCOMPARE(backend.dirty(), false);
        QCOMPARE(backend.speakerModel()->rowCount(), 5 + Backend::kExtraRandomizedSpeakers);

        // Saving and reloading keeps total at 5 + 10 (does not accumulate to 5 + 20).
        const QString savedPath = projectDir.filePath("saved_lectures.parlocue");
        QVERIFY(backend.saveToFile(savedPath));
        Backend reloaded(&picker, cacheDir.path(), "/nonexistent/python");
        QVERIFY(reloaded.loadFromFile(savedPath));
        QCOMPARE(reloaded.dirty(), false);
        QCOMPARE(reloaded.speakerModel()->rowCount(), 5 + Backend::kExtraRandomizedSpeakers);
    }

    void pronunciationsRecentFilesDurationAndReassign()
    {
        QTemporaryDir cacheDir;
        QTemporaryDir projectDir;
        FakeFilePicker picker;
        Backend backend(&picker, cacheDir.path(), "/nonexistent/python");

        backend.importScriptText(
            "Narrator: Today we study TOEFL and SQL systems in class.\n"
            "[pause 3s]\n"
            "Narrator: Notice how TOEFL listening works.\n"
            "Student: Thank you for explaining SQL!\n",
            true, {}, true);

        // Estimated duration accounts for spoken words + pauses + speaker rate.
        const qint64 baseDur = backend.estimatedDurationMs();
        QVERIFY(baseDur > 5000);
        backend.setSpeakerRate(0, 50);
        QVERIFY(backend.estimatedDurationMs() < baseDur);

        // Global + per-project pronunciation rules (project overrides global; whole-word respected).
        backend.addPronunciationRule(false, "TOEFL", "toh-full", true);
        backend.addPronunciationRule(false, "SQL", "sequel", true);
        backend.addPronunciationRule(true, "TOEFL", "toe-full", true);

        const QString spoken = backend.effectiveSpokenText("TOEFL and SQL and TOEFLing");
        QCOMPARE(spoken, QString("toe-full and sequel and TOEFLing"));

        // Cache key reflects pronunciation change while editor text stays untouched.
        const QString pathWithRules = backend.clipPathForLine(backend.lineModel()->items().at(0));
        backend.removePronunciationRule(true, 0);
        const QString pathAfterRemove = backend.clipPathForLine(backend.lineModel()->items().at(0));
        QVERIFY(pathWithRules != pathAfterRemove);
        QVERIFY(backend.lineModel()->items().at(0).text.contains("TOEFL"));

        // Project pronunciations persist inside .parlocue and recentProjects records saved files.
        backend.addPronunciationRule(true, "SQL", "ess-cue-ell", true);
        const QString projPath = projectDir.filePath("pron_test.parlocue");
        QVERIFY(backend.saveToFile(projPath));
        QCOMPARE(backend.recentProjects().size(), 1);

        Backend reloaded(&picker, cacheDir.path(), "/nonexistent/python");
        QCOMPARE(reloaded.recentProjects().size(), 1);
        QCOMPARE(reloaded.globalPronunciations().size(), 2);
        QVERIFY(reloaded.loadFromFile(projPath));
        QCOMPARE(reloaded.projectPronunciations().size(), 1);
        QCOMPARE(reloaded.effectiveSpokenText("SQL TOEFL"), QString("ess-cue-ell toh-full"));

        // Batch reassign all lines of Narrator -> one of the randomized pool speakers, with undo.
        const QString narratorId = reloaded.speakerModel()->items().at(0).id;
        const QString targetPoolId = reloaded.speakerModel()->items().at(2).id;
        reloaded.reassignSpeakerLines(narratorId, targetPoolId);
        QCOMPARE(reloaded.lineModel()->items().at(0).speakerId, targetPoolId);
        QCOMPARE(reloaded.lineModel()->items().at(1).speakerId, targetPoolId);
        reloaded.undo();
        QCOMPARE(reloaded.lineModel()->items().at(0).speakerId, narratorId);

        // openDroppedFile loads a dropped .parlocue via file:// URL.
        Backend dropTarget(&picker, cacheDir.path(), "/nonexistent/python");
        dropTarget.openDroppedFile(QUrl::fromLocalFile(projPath).toString());
        QCOMPARE(dropTarget.lineCount(), 3);
        dropTarget.clearRecentProjects();
        QCOMPARE(dropTarget.recentProjects().size(), 0);
    }

    void exportBySpeakerAndSubtitlesWithFakeTts()
    {
        const QString ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpeg.isEmpty())
            QSKIP("ffmpeg not installed");

        QTemporaryDir tmp;
        const QString fakePython = tmp.filePath("fake_tts.sh");
        const QByteArray script =
            "#!/bin/sh\n"
            "cmd=\"$2\"\n"
            "if [ \"$cmd\" = \"check\" ]; then\n"
            "  echo '{\"ok\":true,\"version\":\"test\"}'\n"
            "  exit 0\n"
            "fi\n"
            "if [ \"$cmd\" = \"synthesize\" ]; then\n"
            "  out=\"\"\n"
            "  while [ $# -gt 0 ]; do\n"
            "    if [ \"$1\" = \"--out\" ]; then out=\"$2\"; fi\n"
            "    shift\n"
            "  done\n"
            "  ffmpeg -loglevel error -f lavfi -i \"sine=frequency=440:duration=0.4\" -c:a libmp3lame -y \"$out\"\n"
            "  exit $?\n"
            "fi\n"
            "exit 1\n";
        write(fakePython, script);
        QVERIFY(QFile::setPermissions(fakePython, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));

        FakeFilePicker picker;
        Backend backend(&picker, tmp.filePath("cache"), fakePython);
        backend.importScriptText(
            "Lecture1: Lecture 1: Glaciers\n"
            "[pause 5s]\n"
            "Lecture1: Glaciers carve U-shaped valleys.\n"
            "Lecture2: Lecture 2: Coral Reefs\n"
            "[pause 5s]\n"
            "Lecture2: Coral polyps build limestone skeletons.\n",
            true, {}, true);

        const QString sectionsDir = tmp.filePath("by_speaker");
        QString err;
        QVERIFY2(backend.exportBySpeakerSync(sectionsDir, 192, false, &err), qPrintable(err));
        QVERIFY(QFileInfo::exists(sectionsDir + "/01_Lecture1.mp3"));
        QVERIFY(QFileInfo::exists(sectionsDir + "/02_Lecture2.mp3"));

        const QString srtPath = tmp.filePath("lesson.srt");
        const QString chPath = tmp.filePath("lesson_chapters.txt");
        QVERIFY2(backend.exportSubtitlesSync(srtPath, chPath, &err), qPrintable(err));

        QFile srtFile(srtPath);
        QVERIFY(srtFile.open(QIODevice::ReadOnly));
        const QString srtText = QString::fromUtf8(srtFile.readAll());
        QVERIFY(srtText.contains("00:00:00,000 --> "));
        QVERIFY(srtText.contains("Lecture 1: Glaciers"));
        QVERIFY(srtText.contains("Coral polyps build limestone skeletons."));

        QFile chFile(chPath);
        QVERIFY(chFile.open(QIODevice::ReadOnly));
        const QString chText = QString::fromUtf8(chFile.readAll());
        QVERIFY(chText.contains("0:00 Lecture 1: Glaciers"));
        QVERIFY(chText.contains("Lecture 2: Coral Reefs"));
    }

    void bundledManualPdfExtractsValidPdf()
    {
        QTemporaryDir cacheDir;
        FakeFilePicker picker;
        Backend backend(&picker, cacheDir.path(), "/nonexistent/python");

        const QUrl url = backend.manualPdfUrl();
        QVERIFY(url.isValid());
        QVERIFY(url.isLocalFile());

        QFile pdf(url.toLocalFile());
        QVERIFY(pdf.exists());
        QVERIFY(pdf.size() > 10000);
        QVERIFY(pdf.open(QIODevice::ReadOnly));
        QCOMPARE(pdf.read(5), QByteArray("%PDF-"));
    }

    void reassignSpeakerOrVoiceUpdatesAllClipsOfSameSpeaker()
    {
        QTemporaryDir cacheDir;
        QVERIFY(cacheDir.isValid());
        Backend backend(nullptr, cacheDir.path());

        const QString script =
            "Alice: First clip of lecture one.\n"
            "Alice: Second clip of lecture one.\n"
            "Alice: Third clip of lecture one.\n"
            "Bob: First clip of lecture two.\n";

        backend.importScriptText(script, true, {}, true, false);
        QCOMPARE(backend.lineModel()->rowCount(), 4);

        const QString s1Id = backend.lineModel()->items().at(0).speakerId;
        const QString s2Id = backend.lineModel()->items().at(3).speakerId;
        QVERIFY(s1Id != s2Id);
        QCOMPARE(backend.lineCountForSpeaker(s1Id), 3);
        QCOMPARE(backend.lineCountForSpeaker(s2Id), 1);

        // Changing speaker voice updates all clips of that speaker and refreshes trailing (Voice) suffix.
        const int s1Idx = backend.speakerIndexForId(s1Id);
        QVERIFY(s1Idx >= 0);
        backend.setSpeakerName(s1Idx, "Lecture 1 (Guy)");
        backend.setSpeakerVoice(s1Idx, "en-US-GuyNeural");
        QCOMPARE(backend.speakerModel()->items().at(s1Idx).name, QString("Lecture 1 (Guy)"));

        QSignalSpy spy(backend.lineModel(), &QAbstractItemModel::dataChanged);
        backend.setSpeakerVoice(s1Idx, "en-US-BrianNeural");
        QVERIFY(spy.count() >= 1);
        QCOMPARE(backend.speakerModel()->items().at(s1Idx).voice, QString("en-US-BrianNeural"));
        QCOMPARE(backend.speakerModel()->items().at(s1Idx).name, QString("Lecture 1 (Brian)"));
        for (int i = 0; i < 3; ++i) {
            QCOMPARE(backend.lineModel()->data(backend.lineModel()->index(i), ScriptLineModel::SpeakerVoiceRole).toString(),
                     QString("en-US-BrianNeural"));
            QCOMPARE(backend.lineModel()->data(backend.lineModel()->index(i), ScriptLineModel::SpeakerVoiceDisplayRole).toString(),
                     QString("Brian"));
        }

        // Adding a speaker without a custom name uses "Lecture N (<Voice>)" consistently.
        backend.addSpeaker();
        const Speaker added = backend.speakerModel()->items().last();
        QVERIFY(added.name.startsWith(QString("Lecture %1 (").arg(backend.speakerModel()->items().size())));
        const QString s3Id = added.id;
        backend.setLineSpeaker(0, s3Id, /*applyToAllOfSameSpeaker=*/true);
        QCOMPARE(backend.lineCountForSpeaker(s1Id), 0);
        QCOMPARE(backend.lineCountForSpeaker(s3Id), 3);
        QCOMPARE(backend.lineModel()->items().at(0).speakerId, s3Id);
        QCOMPARE(backend.lineModel()->items().at(1).speakerId, s3Id);
        QCOMPARE(backend.lineModel()->items().at(2).speakerId, s3Id);
        QCOMPARE(backend.lineModel()->items().at(3).speakerId, s2Id);

        // Undo restores all 3 clips back to s1 in one step.
        backend.undo();
        QCOMPARE(backend.lineCountForSpeaker(s1Id), 3);
        QCOMPARE(backend.lineCountForSpeaker(s3Id), 0);

        // Single-line reassignment still works when applyToAllOfSameSpeaker is false.
        backend.setLineSpeaker(0, s3Id, /*applyToAllOfSameSpeaker=*/false);
        QCOMPARE(backend.lineCountForSpeaker(s3Id), 1);
        QCOMPARE(backend.lineCountForSpeaker(s1Id), 2);
    }

private:
    static void write(const QString &path, const QByteArray &contents)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(contents), contents.size());
    }
};

QTEST_MAIN(ParloCueTests)
#include "parlocue_tests.moc"
