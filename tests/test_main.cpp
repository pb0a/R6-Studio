// R6 STUDIO core test-suite (Qt Test).
// Covers: INI round-trips and edits, validation, Apply-to-All transactions (backups,
// rollback, journal recovery), backup restore, sensitivity and multiplier maths,
// the generator, preset import/persistence, the pro database, themes and settings.

#include "core/appearance/StyleSheet.h"
#include "core/appearance/Theme.h"
#include "core/backup/BackupManager.h"
#include "core/backup/LastChange.h"
#include "core/file_manager/ConfigDiscovery.h"
#include "core/file_manager/GameDetector.h"
#include "core/ini/ApplyEngine.h"
#include "core/ini/IniDiff.h"
#include "core/ini/IniDocument.h"
#include "core/ini/IniValidator.h"
#include "core/ini/ScreenSettings.h"
#include "core/ini/SiegeKeys.h"
#include "core/multiplier/MultiplierCalculator.h"
#include "core/presets/PresetImporter.h"
#include "core/presets/PresetStore.h"
#include "core/pro_settings/ProDatabase.h"
#include "core/sensitivity/SensitivityGenerator.h"
#include "core/sensitivity/SensitivityMath.h"
#include "core/settings/AppSettings.h"
#include "core/utilities/FileUtil.h"
#include "core/utilities/Paths.h"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

using namespace r6;

namespace {

const char *kSampleIni =
    "; Rainbow Six Siege settings\r\n"
    "[DISPLAY]\r\n"
    "ResolutionWidth=1920\r\n"
    "ResolutionHeight=1080\r\n"
    "SomeFutureKey=abc\r\n"
    "\r\n"
    "[INPUT]\r\n"
    "; Mouse sensitivities\r\n"
    "MouseYawSensitivity=10\r\n"
    "MousePitchSensitivity=10\r\n"
    "MouseSensitivityMultiplierUnit=0.020000\r\n"
    "XFactorAiming=0.020000\r\n"
    "ADSMouseSensitivity1x=50\r\n"
    "UnknownInputThing = 7\r\n"
    "\r\n"
    "[AUDIO]\r\n"
    "Volume=80\r\n";

// (moc cannot parse raw string literals inside the test class, so JSON fixtures live here.)
const char *kGenericJson =
    "{\"name\":\"Mine\",\"dpi\":1600,\"sensitivity\":{\"horizontal\":5,\"vertical\":5},\"multiplier\":0.01}";
const char *kExtraProJson =
    "{\"format\":\"r6studio-pro-db\",\"players\":[{\"id\":\"test-player\",\"name\":\"Test Player\",\"dpi\":800,"
    "\"horizontal\":10,\"vertical\":10,\"multiplier\":0.02,\"verification\":\"unverified\","
    "\"source\":{\"name\":\"Test\",\"url\":\"https://example.invalid\",\"retrieved\":\"2026-01-01\"},"
    "\"lastVerified\":\"2026-01-01\"}]}";

const char *kBuddyMeta =
    "{\"name\":\"Buddy\",\"description\":\"Plays entry\",\"dpi\":800,\"team\":\"Squad\"}";
// Settings file written by R6 STUDIO 1.0 (before custom themes and profile categories existed).
const char *kOldSettingsJson =
    "{\"appearance\":{\"theme\":\"luxury\",\"overrides\":{\"primaryAccent\":\"#12ab34\"},\"radius\":10},"
    "\"profile\":{\"name\":\"Old\",\"settings\":{\"dpi\":800,\"horizontal\":9,\"vertical\":9}},\"favoritePros\":[\"shaiiko-g2-esports\"]}";
const char *kOldCommunityJson =
    "{\"format\":\"r6studio-pro-db\",\"version\":1,\"players\":[{\"id\":\"community-old-friend\",\"name\":\"Old Friend\","
    "\"dpi\":400,\"horizontal\":15,\"vertical\":15,\"multiplier\":0.02,\"verification\":\"community\",\"userAdded\":true}]}";

bool writeFile(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    return f.write(data) == data.size();
}

QByteArray readFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}

/// A representative current GameSettings.ini (Version 2, every section, the game's comments, CRLF).
QByteArray representativeIni()
{
    QByteArray b = readFile(QStringLiteral(R6_SOURCE_DIR) + QStringLiteral("/tests/data/GameSettings_v2_sample.ini"));
    b.replace("\r\n", "\n");
    b.replace("\n", "\r\n");
    return b;
}

} // namespace

class CoreTests : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_tmp;

    QString makeTargets(const QString &sub, int count)
    {
        const QString root = m_tmp.filePath(sub + QStringLiteral("/Documents/My Games/Rainbow Six - Siege"));
        for (int i = 0; i < count; ++i)
            writeFile(root + QStringLiteral("/account-%1/GameSettings.ini").arg(i), kSampleIni);
        return root;
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_tmp.isValid());
        Paths::setDataDirOverride(m_tmp.filePath(QStringLiteral("appdata")));
    }

    // ---------------------------------------------------------------- INI
    void iniRoundTripIsByteExact()
    {
        const QByteArray bytes(kSampleIni);
        QCOMPARE(IniDocument::fromBytes(bytes).serialize(), bytes);
        const QByteArray lf = QByteArray(kSampleIni).replace("\r\n", "\n");
        QCOMPARE(IniDocument::fromBytes(lf).serialize(), lf);
        const QByteArray bom = QByteArray("\xEF\xBB\xBF") + bytes;
        QCOMPARE(IniDocument::fromBytes(bom).serialize(), bom);
        const QByteArray noTrailing = "[A]\nx=1";
        QCOMPARE(IniDocument::fromBytes(noTrailing).serialize(), noTrailing);
    }

    void iniUtf16RoundTrip()
    {
        QString text = QString::fromLatin1(kSampleIni);
        QByteArray utf16("\xFF\xFE", 2);
        utf16.append(reinterpret_cast<const char *>(text.utf16()), text.size() * 2);
        const IniDocument doc = IniDocument::fromBytes(utf16);
        QCOMPARE(doc.encoding(), IniDocument::Encoding::Utf16LE);
        QCOMPARE(doc.value(QStringLiteral("INPUT"), QStringLiteral("MouseYawSensitivity")).value(), QStringLiteral("10"));
        QCOMPARE(doc.serialize(), utf16);
    }

    void iniLookupAndEdit()
    {
        IniDocument doc = IniDocument::fromBytes(kSampleIni);
        QCOMPARE(doc.sections(), (QStringList{QStringLiteral("DISPLAY"), QStringLiteral("INPUT"), QStringLiteral("AUDIO")}));
        QCOMPARE(doc.value(QStringLiteral("input"), QStringLiteral("mouseyawsensitivity")).value(), QStringLiteral("10"));
        QCOMPARE(doc.value(QStringLiteral("INPUT"), QStringLiteral("UnknownInputThing")).value(), QStringLiteral("7"));

        QVERIFY(doc.setValue(QStringLiteral("INPUT"), QStringLiteral("MouseYawSensitivity"), QStringLiteral("12")));
        QVERIFY(!doc.setValue(QStringLiteral("INPUT"), QStringLiteral("MouseYawSensitivity"), QStringLiteral("12")));
        QVERIFY(doc.setValue(QStringLiteral("INPUT"), QStringLiteral("UnknownInputThing"), QStringLiteral("8")));
        QVERIFY(doc.setValue(QStringLiteral("INPUT"), QStringLiteral("ADSMouseSensitivity2xHalf"), QStringLiteral("60")));
        QVERIFY(doc.setValue(QStringLiteral("NEWSECTION"), QStringLiteral("Foo"), QStringLiteral("1")));

        const QString out = QString::fromUtf8(doc.serialize());
        QVERIFY(out.contains(QStringLiteral("MouseYawSensitivity=12\r\n")));
        QVERIFY(out.contains(QStringLiteral("UnknownInputThing = 8\r\n"))); // spacing preserved
        QVERIFY(out.contains(QStringLiteral("; Mouse sensitivities\r\n")));  // comments preserved
        QVERIFY(out.contains(QStringLiteral("SomeFutureKey=abc\r\n")));      // unknown entries preserved
        QVERIFY(out.contains(QStringLiteral("[NEWSECTION]\r\nFoo=1\r\n")));
        // new key is placed inside [INPUT], before [AUDIO]
        QVERIFY(out.indexOf(QStringLiteral("ADSMouseSensitivity2xHalf=60")) < out.indexOf(QStringLiteral("[AUDIO]")));
        QVERIFY(out.indexOf(QStringLiteral("ADSMouseSensitivity2xHalf=60")) > out.indexOf(QStringLiteral("[INPUT]")));
    }

    void iniValidation()
    {
        const auto ok = IniValidator::validateImport(IniDocument::fromBytes(kSampleIni));
        QVERIFY(ok.ok());
        QVERIFY(ok.looksLikeSiege);
        QVERIFY(ok.recognizedKeys >= 4);

        const auto empty = IniValidator::validateImport(IniDocument::fromText(QStringLiteral("just text\n")));
        QVERIFY(!empty.ok());

        const auto bad = IniValidator::validateImport(IniDocument::fromText(QStringLiteral("[INPUT]\nMouseYawSensitivity=fast\n")));
        QVERIFY(!bad.ok());

        bool isError = false;
        QVERIFY(!IniValidator::checkValue(QStringLiteral("MouseYawSensitivity"), QStringLiteral("150"), &isError).isEmpty());
        QVERIFY(!isError); // out of known range is a warning, not an error
        QVERIFY(!IniValidator::checkValue(QStringLiteral("MouseSensitivityMultiplierUnit"), QStringLiteral("0"), &isError).isEmpty());
        QVERIFY(isError);
        QVERIFY(IniValidator::checkValue(QStringLiteral("NotAVerifiedKey"), QStringLiteral("whatever")).isEmpty());

        const auto wrongName = IniValidator::validateTarget(IniDocument::fromBytes(kSampleIni), QStringLiteral("C:/x/Other.ini"));
        QVERIFY(!wrongName.ok());
    }

    void iniDiff()
    {
        IniDocument a = IniDocument::fromBytes(kSampleIni);
        IniDocument b = IniDocument::fromBytes(kSampleIni);
        b.setValue(QStringLiteral("INPUT"), QStringLiteral("MouseYawSensitivity"), QStringLiteral("11"));
        b.removeKey(QStringLiteral("AUDIO"), QStringLiteral("Volume"));
        b.setValue(QStringLiteral("INPUT"), QStringLiteral("NewKey"), QStringLiteral("1"));
        const auto d = IniDiff::compare(a, b);
        QCOMPARE(d.size(), 3);
        int changed = 0, onlyA = 0, onlyB = 0;
        for (const auto &e : d) {
            changed += e.kind == DiffEntry::Kind::Changed;
            onlyA += e.kind == DiffEntry::Kind::OnlyA;
            onlyB += e.kind == DiffEntry::Kind::OnlyB;
        }
        QCOMPARE(changed, 1);
        QCOMPARE(onlyA, 1);
        QCOMPARE(onlyB, 1);
    }

    void gameCommentDocumentation()
    {
        const IniDocument doc = IniDocument::fromText(QStringLiteral(
            "[DISPLAY]\n;ResolutionXXX    => 0 for autodetection\n;InitialWindowPositionX/Y => -1 for centering\n"
            ";NVReflex. 0 : Disable, 1 : ReflexOn\n;DataCenterHint => \n;    default (ping based)\n;    eu-west-1\n"
            "ResolutionWidth=1920\n[DISPLAY_SETTINGS]\n;DefaultFOV       => Default vertical field of view (degrees)\nDefaultFOV=84.000000\n"));
        QCOMPARE(doc.commentDocFor(QStringLiteral("DefaultFOV")), QStringLiteral("Default vertical field of view (degrees)"));
        QCOMPARE(doc.commentDocFor(QStringLiteral("ResolutionHeight")), QStringLiteral("0 for autodetection"));
        QCOMPARE(doc.commentDocFor(QStringLiteral("InitialWindowPositionY")), QStringLiteral("-1 for centering"));
        QCOMPARE(doc.commentDocFor(QStringLiteral("NVReflex")), QStringLiteral("0 : Disable, 1 : ReflexOn"));
        QVERIFY(doc.commentDocFor(QStringLiteral("DataCenterHint")).contains(QStringLiteral("eu-west-1")));
        QVERIFY(doc.commentDocFor(QStringLiteral("SomethingElse")).isEmpty());
        // FOV is read from DefaultFOV and written back to [DISPLAY_SETTINGS]
        QString src;
        const SensitivityProfile p = SensitivityProfile::fromIni(doc, &src);
        QCOMPARE(*p.fov, 84.0);
        QCOMPARE(src, QStringLiteral("DISPLAY_SETTINGS/DefaultFOV"));
        bool hasFov = false;
        for (const IniValue &v : p.toIniValues())
            hasFov |= v.section == QLatin1String("DISPLAY_SETTINGS") && v.key == QLatin1String("DefaultFOV") && v.value == QLatin1String("84.000000");
        QVERIFY(hasFov);
        QVERIFY(IniValidator::checkValue(QStringLiteral("DefaultFOV"), QStringLiteral("84.000000")).isEmpty());
    }

    void version2FilePreservesOverallSensitivity()
    {
        // Layout of current (Version=2) files: an overall MouseSensitivity next to yaw/pitch.
        const QString text = QStringLiteral("[GENERAL]\r\nVersion=2\r\n\r\n[INPUT]\r\nYawSensitivity=35\r\nMouseSensitivity=50\r\n"
                                            "MouseYawSensitivity=100\r\nMousePitchSensitivity=100\r\nMouseSensitivityMultiplierUnit=0.000500\r\n"
                                            "ADSMouseSensitivity1x=28\r\nADSMouseSensitivity8x=84\r\n");
        const IniDocument doc = IniDocument::fromText(text);
        SensitivityProfile p = SensitivityProfile::fromIni(doc);
        QCOMPARE(*p.overall, 50.0);
        QCOMPARE(*p.horizontal, 100.0); // MouseYawSensitivity, not the gamepad YawSensitivity
        QCOMPARE(*p.multiplier, 0.0005);
        for (const IniValue &v : p.toIniValues())
            QVERIFY(v.key != QLatin1String("MouseSensitivity")); // never written

        // onlyExistingKeys: a 3.5x value is not added to a file that has no such key.
        const QString root = m_tmp.filePath(QStringLiteral("v2/Documents/My Games/Rainbow Six - Siege/acc"));
        writeFile(root + QStringLiteral("/GameSettings.ini"), text.toUtf8());
        p.adsScopes[scopeIndexForId(QStringLiteral("3.5x"))] = 60;
        p.multiplier = 0.000525;
        ApplyOptions opt;
        opt.onlyExistingKeys = true;
        const ApplyPlan plan = ApplyEngine::plan(p.toIniValues(), {root + QStringLiteral("/GameSettings.ini")}, opt);
        QVERIFY(plan.allOk());
        bool skippedMissing = false;
        for (const ChangeEntry &c : plan.targets.first().changes)
            skippedMissing |= c.key == QLatin1String("ADSMouseSensitivity4x") && c.skipped;
        QVERIFY(skippedMissing);
        BackupManager backups(m_tmp.filePath(QStringLiteral("v2.json")), m_tmp.filePath(QStringLiteral("v2-b")));
        ApplyEngine engine(&backups, m_tmp.filePath(QStringLiteral("v2-j")));
        QVERIFY(engine.execute(plan, opt).success);
        const QString out = QString::fromUtf8(readFile(root + QStringLiteral("/GameSettings.ini")));
        QVERIFY(out.contains(QStringLiteral("MouseSensitivityMultiplierUnit=0.000525")));
        QVERIFY(out.contains(QStringLiteral("MouseSensitivity=50")));
        QVERIFY(out.contains(QStringLiteral("YawSensitivity=35")));
        QVERIFY(!out.contains(QStringLiteral("ADSMouseSensitivity4x")));
    }

    void scopesOfTheCurrentGame()
    {
        // The game's 3.5x lives under the old 4x key; 1.5x, 2x, 3x and 12x are gone.
        QStringList labels;
        for (const ScopeDef &s : scopes())
            labels << QString::fromLatin1(s.label);
        QCOMPARE(labels.join(QLatin1Char(' ')), QStringLiteral("1.0x 2.5x 3.5x 5.0x 8.0x"));
        QCOMPARE(QString::fromLatin1(scopes()[scopeIndexForId(QStringLiteral("3.5x"))].iniKey), QStringLiteral("ADSMouseSensitivity4x"));
        for (const char *gone : {"1.5x", "2x", "2.0x", "3x", "7x"})
            QCOMPARE(scopeIndexForId(QString::fromLatin1(gone)), -1);
        bool older = false;
        QCOMPARE(scopeIndexForId(QStringLiteral("4x"), &older), scopeIndexForId(QStringLiteral("3.5x")));
        QVERIFY(older);
        QCOMPARE(scopeIndexForId(QStringLiteral("12.0x"), &older), scopeIndexForId(QStringLiteral("8x")));
        QVERIFY(older);
        QCOMPARE(scopeIndexForId(QStringLiteral("ADSMouseSensitivity4x"), &older), scopeIndexForId(QStringLiteral("3.5x")));
        QVERIFY(!older);
        QVERIFY(isOldScopeKey(QStringLiteral("ADSMouseSensitivity1xHalf")) && isOldScopeKey(QStringLiteral("ADSGamepadSensitivity2x"))
                && isOldScopeKey(QStringLiteral("ADSMouseSensitivity12x")));
        for (const ScopeDef &s : scopes())
            QVERIFY(!isOldScopeKey(QString::fromLatin1(s.iniKey)));

        // Values saved by older versions of R6 Studio, where the 3.5x of a file was called 4x.
        auto ads = [](const char *json) { return SensitivityProfile::fromJson(QJsonDocument::fromJson(json).object()).adsScopes; };
        const auto stored = ads(R"({"ads":{"1x":28,"1.5x":50,"2x":50,"2.5x":56,"3x":50,"4x":72,"5x":85,"12x":85}})");
        QCOMPARE(*stored[1], 56.0);
        QCOMPARE(*stored[2], 72.0);
        QCOMPARE(*stored[4], 85.0);
        const auto both = ads(R"({"ads":{"12x":85,"3.5x":60,"4x":72,"8x":55}})");
        QCOMPARE(*both[2], 60.0); // the scope's own name goes first
        QCOMPARE(*both[4], 55.0);
        // A file only ever gets sliders the game still uses.
        SensitivityProfile p;
        p.adsScopes = stored;
        for (const IniValue &v : p.toIniValues())
            QVERIFY(!isOldScopeKey(v.key));
        // An INI shared by an older version.
        const auto old = PresetImporter::fromIni(IniDocument::fromText(QStringLiteral("[INPUT]\nMouseYawSensitivity=10\nADSMouseSensitivity3xHalf=61\nADSMouseSensitivity12x=77\n")), QStringLiteral("o"));
        QCOMPARE(*old.presets.first().settings.adsScopes[2], 61.0);
        QCOMPARE(*old.presets.first().settings.adsScopes[4], 77.0);
    }

    void travelWithEveryScope()
    {
        // senscalc.org, vertical FOV 90 and slider 50: 1.0x turns at 85.4%, 2.5x at 34.2%, 3.5x at 24.0% and 5.0x at 17.5% of hipfire.
        const double expected[] = {0.854, 0.342, 0.240, 0.175};
        for (int i = 0; i < 4; ++i)
            QVERIFY(std::abs(sens::adsSpeed(50, 0.02, scopes()[i].fovFactor, 90, 16.0 / 9) - expected[i]) < 0.001);
        // More than 150 degrees sideways is cut off, so an ultra-wide picture gets a smaller vertical view.
        QVERIFY(sens::adsSpeed(50, 0.02, 0.42, 90, 48.0 / 9) > sens::adsSpeed(50, 0.02, 0.42, 90, 16.0 / 9));

        SensitivityProfile p;
        p.dpi = 800; p.horizontal = 10; p.adsUseSpecific = true; p.adsScopes[0] = 50;
        QVERIFY(p.hipfireCm() && !p.scopeCm(0)); // the field of view is missing
        p.fov = 90;
        QVERIFY(std::abs(*p.scopeCm(0) - *p.hipfireCm() / 0.854) < 0.05);
        QVERIFY(!p.scopeCm(1)); // no slider for it
        p.adsScopes[0] = 100;
        QVERIFY(std::abs(*p.scopeCm(0) - *p.hipfireCm() / 0.854 / 2) < 0.05);
        p.adsUseSpecific = false; // one slider for every scope
        p.adsGlobal = 50;
        QVERIFY(std::abs(*p.scopeCm(0) - *p.hipfireCm() / 0.854) < 0.05);
        QVERIFY(p.scopeCm(4));
    }

    void screenSettings()
    {
        const IniDocument doc = IniDocument::fromBytes(readFile(QStringLiteral(R6_SOURCE_DIR) + QStringLiteral("/tests/data/GameSettings_v2_sample.ini")));
        ScreenSettings s = ScreenSettings::fromIni(doc);
        QCOMPARE(s.resolution, QSize(1920, 1080));
        QCOMPARE(*s.windowMode, int(ScreenSettings::Borderless));
        QCOMPARE(ScreenSettings::aspectName(*s.aspect), QStringLiteral("4:3"));
        QCOMPARE(*ScreenSettings::aspectFor(QStringLiteral("16:9")), 7);
        QCOMPARE(*ScreenSettings::aspectFor(QStringLiteral("1.333")), 3);
        QVERIFY(!ScreenSettings::aspectFor(QStringLiteral("32:9")) && !ScreenSettings::aspectFor(QString()));
        QCOMPARE(ScreenSettings::sizeFrom(QStringLiteral("1920 x 1080 (your screen)")), QSize(1920, 1080));
        QCOMPARE(ScreenSettings::sizeFrom(QStringLiteral("1440x1080")), QSize(1440, 1080));
        for (const char *wrong : {"", "1440", "12x9", "1440 x", "99999x99999"})
            QVERIFY(ScreenSettings::sizeFrom(QString::fromLatin1(wrong)).isEmpty());

        // Every changed value ends up in the game's own keys.
        const QString file = m_tmp.filePath(QStringLiteral("screen/Documents/My Games/Rainbow Six - Siege/acc/GameSettings.ini"));
        writeFile(file, readFile(QStringLiteral(R6_SOURCE_DIR) + QStringLiteral("/tests/data/GameSettings_v2_sample.ini")));
        s.fov = 90;
        s.resolution = QSize(1440, 1080);
        s.windowMode = ScreenSettings::Fullscreen;
        s.aspect = ScreenSettings::AsScreen;
        ApplyOptions opt;
        opt.onlyExistingKeys = true;
        BackupManager backups(m_tmp.filePath(QStringLiteral("screen.json")), m_tmp.filePath(QStringLiteral("screen-b")));
        ApplyEngine engine(&backups, m_tmp.filePath(QStringLiteral("screen-j")));
        QVERIFY(engine.execute(ApplyEngine::plan(s.toIniValues(), {file}, opt), opt).success);
        const IniDocument after = IniDocument::fromBytes(readFile(file));
        QCOMPARE(*after.value(QStringLiteral("DISPLAY_SETTINGS"), QStringLiteral("DefaultFOV")), QStringLiteral("90.000000"));
        QCOMPARE(*after.value(QStringLiteral("DISPLAY_SETTINGS"), QStringLiteral("ResolutionWidth")), QStringLiteral("1440"));
        QCOMPARE(*after.value(QStringLiteral("DISPLAY_SETTINGS"), QStringLiteral("WindowMode")), QStringLiteral("0"));
        QCOMPARE(*after.value(QStringLiteral("DISPLAY_SETTINGS"), QStringLiteral("AspectRatio")), QStringLiteral("0"));

        // A sensitivity carries its field of view and aspect ratio into the game too, with or without the scopes.
        SensitivityProfile p;
        p.fov = 88;
        p.aspectRatio = QStringLiteral("16:10");
        for (bool ads : {false, true}) {
            QStringList written;
            for (const IniValue &v : p.toIniValues(ads))
                written << v.key + QLatin1Char('=') + v.value;
            QVERIFY(written.contains(QStringLiteral("DefaultFOV=88.000000")) && written.contains(QStringLiteral("AspectRatio=5")));
        }
        QCOMPARE(SensitivityProfile::fromIni(doc).aspectRatio, QStringLiteral("4:3"));
        QCOMPARE(readableValue(QStringLiteral("WindowMode"), QStringLiteral("2")), QStringLiteral("Borderless window"));
        QCOMPARE(readableValue(QStringLiteral("AspectRatio"), QStringLiteral("0")), QStringLiteral("Same as the screen"));
    }

    void categorization()
    {
        QCOMPARE(categorize(QStringLiteral("INPUT"), QStringLiteral("MouseYawSensitivity")), Category::Mouse);
        QCOMPARE(categorize(QStringLiteral("DISPLAY"), QStringLiteral("ResolutionWidth")), Category::Resolution);
        QCOMPARE(categorize(QStringLiteral("AUDIO"), QStringLiteral("Anything")), Category::Audio);
        QCOMPARE(categorize(QStringLiteral("DISPLAY"), QStringLiteral("Brightness")), Category::Display);
        QCOMPARE(categorize(QStringLiteral("GENERAL"), QStringLiteral("Version")), Category::System);
        QCOMPARE(categorize(QStringLiteral("HARDWARE_INFO"), QStringLiteral("CPUScore")), Category::System);
        QCOMPARE(categorize(QStringLiteral("DISPLAY"), QStringLiteral("GPUAdapterInfo")), Category::System);
        QCOMPARE(categorize(QStringLiteral("INPUT"), QStringLiteral("YawSensitivity")), Category::Controls);       // gamepad
        QCOMPARE(categorize(QStringLiteral("INPUT"), QStringLiteral("ADSGamepadSensitivity1x")), Category::Controls);
        QCOMPARE(categorize(QStringLiteral("INPUT"), QStringLiteral("MouseScroll")), Category::Mouse);
    }

    // ---------------------------------------------------------------- Discovery
    void discoveryFindsEveryAccountFolder()
    {
        const QString root = makeTargets(QStringLiteral("disc"), 3);
        writeFile(root + QStringLiteral("/not-a-config/readme.txt"), "x");
        const auto found = ConfigDiscovery::scanFolder(root, 1, true);
        QCOMPARE(found.size(), 3);
        for (const auto &t : found) {
            QVERIFY(t.accountId.startsWith(QStringLiteral("account-")));
            QVERIFY(t.manual);
        }
        const auto viaDiscover = ConfigDiscovery::discover({root});
        int manual = 0;
        for (const auto &t : viaDiscover.targets)
            manual += t.manual;
        QCOMPARE(manual, 3);
    }

    // ---------------------------------------------------------------- Apply to all
    void applyToAllWritesBacksUpAndPreserves()
    {
        const QString root = makeTargets(QStringLiteral("apply"), 3);
        const auto targets = ConfigDiscovery::scanFolder(root, 1, true);
        QStringList paths;
        for (const auto &t : targets)
            paths << t.filePath;

        BackupManager backups(m_tmp.filePath(QStringLiteral("apply-backups.json")), m_tmp.filePath(QStringLiteral("apply-backups")));
        ApplyEngine engine(&backups, m_tmp.filePath(QStringLiteral("apply-journal")));

        const IniDocument import = IniDocument::fromText(QStringLiteral("[INPUT]\nMouseYawSensitivity=14\nMousePitchSensitivity=13\n[AUDIO]\nVolume=55\n"));
        ApplyOptions opt;
        const ApplyPlan plan = ApplyEngine::plan(IniDiff::valuesOf(import), paths, opt);
        QVERIFY(plan.allOk());
        QCOMPARE(plan.filesToModify(), 3);
        QCOMPARE(plan.totalChanges(), 9);

        const ApplyResult res = engine.execute(plan, opt);
        QVERIFY2(res.success, qPrintable(res.message));
        for (const auto &f : res.files) {
            QCOMPARE(f.status, ApplyFileResult::Status::Applied);
            const QString text = QString::fromUtf8(readFile(f.path));
            QVERIFY(text.contains(QStringLiteral("MouseYawSensitivity=14\r\n")));
            QVERIFY(text.contains(QStringLiteral("MousePitchSensitivity=13\r\n")));
            QVERIFY(text.contains(QStringLiteral("Volume=55\r\n")));
            QVERIFY(text.contains(QStringLiteral("SomeFutureKey=abc")));                       // unknown preserved
            QVERIFY(text.contains(QStringLiteral("MouseSensitivityMultiplierUnit=0.020000"))); // untouched key preserved
            // backup is byte-identical to the original
            const auto entry = backups.find(f.backupId);
            QVERIFY(entry.has_value());
            QCOMPARE(readFile(entry->backupPath), QByteArray(kSampleIni));
        }
        QCOMPARE(engine.pendingTransactions().size(), 0);

        // Restore puts the original back (and backs up the current state first).
        const QString first = res.files.first().path;
        QString err;
        QVERIFY2(backups.restore(res.files.first().backupId, &err), qPrintable(err));
        QCOMPARE(readFile(first), QByteArray(kSampleIni));
        QVERIFY(backups.entriesFor(first).size() >= 2);
    }

    void applyCategoryFilterAndExclusions()
    {
        const QString root = makeTargets(QStringLiteral("filter"), 1);
        const QString path = ConfigDiscovery::scanFolder(root, 1, true).first().filePath;
        const IniDocument import = IniDocument::fromText(QStringLiteral("[INPUT]\nMouseYawSensitivity=20\nMousePitchSensitivity=20\n[AUDIO]\nVolume=10\n"));
        ApplyOptions opt;
        opt.categories = {Category::Mouse};
        opt.excludedChangeIds = {QStringLiteral("input/mousepitchsensitivity")};
        const ApplyPlan plan = ApplyEngine::plan(IniDiff::valuesOf(import), {path}, opt);
        QVERIFY(plan.allOk());
        QCOMPARE(plan.totalChanges(), 1);
        BackupManager backups(m_tmp.filePath(QStringLiteral("f.json")), m_tmp.filePath(QStringLiteral("f-b")));
        ApplyEngine engine(&backups, m_tmp.filePath(QStringLiteral("f-j")));
        QVERIFY(engine.execute(plan, opt).success);
        const QString text = QString::fromUtf8(readFile(path));
        QVERIFY(text.contains(QStringLiteral("MouseYawSensitivity=20")));
        QVERIFY(text.contains(QStringLiteral("MousePitchSensitivity=10")));
        QVERIFY(text.contains(QStringLiteral("Volume=80")));
    }

    void applyRollsBackOnFailure()
    {
        const QString root = makeTargets(QStringLiteral("rollback"), 3);
        QStringList paths;
        for (const auto &t : ConfigDiscovery::scanFolder(root, 1, true))
            paths << t.filePath;
        BackupManager backups(m_tmp.filePath(QStringLiteral("rb.json")), m_tmp.filePath(QStringLiteral("rb-b")));
        ApplyEngine engine(&backups, m_tmp.filePath(QStringLiteral("rb-j")));
        ApplyOptions opt;
        opt.simulateFailureAt = 2; // third file fails after two were written
        const ApplyPlan plan = ApplyEngine::plan(IniDiff::valuesOf(IniDocument::fromText(QStringLiteral("[INPUT]\nMouseYawSensitivity=33\n"))), paths, opt);
        const ApplyResult res = engine.execute(plan, opt);
        QVERIFY(!res.success);
        QVERIFY(res.rolledBack);
        for (const QString &p : paths)
            QCOMPARE(readFile(p), QByteArray(kSampleIni)); // nothing left partially modified
        QCOMPARE(res.files[0].status, ApplyFileResult::Status::RolledBack);
        QCOMPARE(res.files[2].status, ApplyFileResult::Status::Failed);
        QCOMPARE(engine.pendingTransactions().size(), 0);
    }

    void applyRefusesUnsafeTargetsAndReadOnly()
    {
        const QString root = makeTargets(QStringLiteral("unsafe"), 2);
        const auto targets = ConfigDiscovery::scanFolder(root, 1, true);
        const QString other = m_tmp.filePath(QStringLiteral("unsafe/other.ini"));
        writeFile(other, kSampleIni);
        const auto values = IniDiff::valuesOf(IniDocument::fromText(QStringLiteral("[INPUT]\nMouseYawSensitivity=40\n")));

        ApplyOptions opt;
        ApplyPlan plan = ApplyEngine::plan(values, {targets[0].filePath, other}, opt);
        QVERIFY(!plan.allOk()); // other.ini is not GameSettings.ini
        BackupManager backups(m_tmp.filePath(QStringLiteral("u.json")), m_tmp.filePath(QStringLiteral("u-b")));
        ApplyEngine engine(&backups, m_tmp.filePath(QStringLiteral("u-j")));
        QVERIFY(!engine.execute(plan, opt).success);
        QCOMPARE(readFile(targets[0].filePath), QByteArray(kSampleIni)); // all-or-nothing

        // protected folder: an actual game installation is never written...
        const QString install = m_tmp.filePath(QStringLiteral("unsafe-install/Tom Clancy's Rainbow Six Siege"));
        writeFile(install + QStringLiteral("/RainbowSix.exe"), "MZ");
        writeFile(install + QStringLiteral("/GameSettings.ini"), kSampleIni);
        opt.protectedDirs = {install};
        QVERIFY(!ApplyEngine::plan(values, {install + QStringLiteral("/GameSettings.ini")}, opt).allOk());
        // ...but the settings folder is not a game installation, even if it was registered as the game folder.
        opt.protectedDirs = {root};
        QVERIFY(ApplyEngine::plan(values, {targets[0].filePath}, opt).allOk());
        opt.protectedDirs.clear();

        // read-only
        QVERIFY(fileutil::setReadOnly(targets[1].filePath, true));
        QVERIFY(!ApplyEngine::plan(values, {targets[1].filePath}, opt).allOk());
        opt.allowReadOnly = true;
        plan = ApplyEngine::plan(values, {targets[1].filePath}, opt);
        QVERIFY(plan.allOk());
        QVERIFY(engine.execute(plan, opt).success);
        QVERIFY(fileutil::isReadOnly(targets[1].filePath)); // flag restored
        QVERIFY(QString::fromUtf8(readFile(targets[1].filePath)).contains(QStringLiteral("MouseYawSensitivity=40")));
        fileutil::setReadOnly(targets[1].filePath, false);
    }

    void settingsFolderRegisteredAsGameFolderIsWritable()
    {
        // Reported bug: the game folder had been set to Documents\My Games\Rainbow Six - Siege, so every
        // profile's GameSettings.ini was refused as a "protected" game file. Two profiles, representative file.
        const QByteArray original = representativeIni();
        QVERIFY(original.size() > 3000);
        const QString root = m_tmp.filePath(QStringLiteral("bug/Users/Player One/Documents/My Games/Rainbow Six - Siege"));
        const QStringList profiles = {QStringLiteral("0f1e2d3c-4b5a-4968-8776-655443322110"), QStringLiteral("a1b2c3d4-e5f6-4a7b-8c9d-0e1f2a3b4c5d")};
        QStringList paths;
        for (const QString &p : profiles) {
            paths << root + QLatin1Char('/') + p + QStringLiteral("/GameSettings.ini");
            QVERIFY(writeFile(paths.last(), original));
        }
        QVERIFY(ConfigDiscovery::isSettingsFolder(root));
        QVERIFY(!GameDetector::isGameInstallation(root));
        for (const GameInstall &g : GameDetector::detect(root))
            QVERIFY2(!fileutil::samePath(g.path, root), "the settings folder must not be reported as a game installation");

        ApplyOptions opt;
        opt.protectedDirs = {root}; // exactly what the app passed with the wrong game-folder setting
        opt.onlyExistingKeys = true;
        const IniDocument import = IniDocument::fromText(
            QStringLiteral("[INPUT]\nMouseYawSensitivity=12\nMousePitchSensitivity=12\nMouseSensitivityMultiplierUnit=0.015000\n"));
        const ApplyPlan plan = ApplyEngine::plan(IniDiff::valuesOf(import), paths, opt);
        for (const auto &t : plan.targets)
            QVERIFY2(t.ok, qPrintable(t.error));
        QVERIFY(plan.allOk());
        QCOMPARE(plan.filesToModify(), 2);

        BackupManager backups(m_tmp.filePath(QStringLiteral("bug-backups.json")), m_tmp.filePath(QStringLiteral("bug-backups")));
        ApplyEngine engine(&backups, m_tmp.filePath(QStringLiteral("bug-journal")));
        const ApplyResult res = engine.execute(plan, opt);
        QVERIFY2(res.success, qPrintable(res.message));
        QCOMPARE(engine.pendingTransactions().size(), 0);
        const QList<QByteArray> before = original.split('\n');
        for (const ApplyFileResult &f : res.files) {
            QCOMPARE(f.status, ApplyFileResult::Status::Applied);
            QCOMPARE(f.changed, 3);
            // Only the three sensitivity lines differ; every other byte (comments, CRLF, unknown and
            // undocumented keys such as MouseSensitivity, other sections) is unchanged.
            const QList<QByteArray> after = readFile(f.path).split('\n');
            QCOMPARE(after.size(), before.size());
            int differing = 0;
            for (int i = 0; i < before.size(); ++i) {
                if (before[i] == after[i])
                    continue;
                ++differing;
                QVERIFY2(after[i] == "MouseYawSensitivity=12\r" || after[i] == "MousePitchSensitivity=12\r"
                             || after[i] == "MouseSensitivityMultiplierUnit=0.015000\r",
                         after[i].constData());
            }
            QCOMPARE(differing, 3);
            // Verified backup of the original.
            const auto entry = backups.find(f.backupId);
            QVERIFY(entry.has_value());
            QCOMPARE(readFile(entry->backupPath), original);
        }
    }

    void gameInstallationsStayProtected()
    {
        const QByteArray ini = representativeIni();
        const QString install = m_tmp.filePath(QStringLiteral("games/Tom Clancy's Rainbow Six Siege"));
        writeFile(install + QStringLiteral("/RainbowSix.exe"), "MZ");
        const QStringList inside = {install + QStringLiteral("/GameSettings.ini"), install + QStringLiteral("/cfg/GameSettings.ini"),
                                    install + QStringLiteral("/My Games/Rainbow Six - Siege/p1/GameSettings.ini")};
        for (const QString &f : inside)
            writeFile(f, ini);
        QVERIFY(GameDetector::isGameInstallation(install));
        QVERIFY(fileutil::samePath(GameDetector::installationContaining(inside[1]), install));
        // Refused whether the installation was detected (protected) or not.
        for (const QStringList &prot : {QStringList{}, QStringList{install}}) {
            for (const QString &f : inside) {
                QString reason;
                QVERIFY2(!IniValidator::isSafeTargetPath(f, prot, &reason), qPrintable(f));
                QVERIFY2(reason.contains(QStringLiteral("installation folder")), qPrintable(reason));
            }
        }
        ApplyOptions opt;
        opt.protectedDirs = {install};
        const auto values = IniDiff::valuesOf(IniDocument::fromText(QStringLiteral("[INPUT]\nMouseYawSensitivity=40\n")));
        QVERIFY(!ApplyEngine::plan(values, inside, opt).allOk());
        for (const QString &f : inside)
            QCOMPARE(readFile(f), ini);

        // Installations are also recognised by the game's data archives.
        const QString dataOnly = m_tmp.filePath(QStringLiteral("games2/R6"));
        writeFile(dataOnly + QStringLiteral("/datapc64_merged_bnk_textures1.forge"), "x");
        QVERIFY(GameDetector::isGameInstallation(dataOnly));

        // A registered game folder that is not an installation keeps protecting everything that is
        // not a validated Siege settings file...
        QString reason;
        const QString odd = m_tmp.filePath(QStringLiteral("odd/GameFolder"));
        writeFile(odd + QStringLiteral("/GameSettings.ini"), ini);
        QVERIFY(!IniValidator::isSafeTargetPath(odd + QStringLiteral("/GameSettings.ini"), {odd}, &reason));
        QVERIFY2(reason.contains(QStringLiteral("set as the Rainbow Six Siege game folder")), qPrintable(reason));
        // ...including settings-folder files whose content is not a Siege configuration.
        const QString fakeRoot = m_tmp.filePath(QStringLiteral("odd2/Documents/My Games/Rainbow Six - Siege"));
        writeFile(fakeRoot + QStringLiteral("/p1/GameSettings.ini"), "[SOMETHING]\r\nfoo=1\r\n");
        QVERIFY(!IniValidator::isSafeTargetPath(fakeRoot + QStringLiteral("/p1/GameSettings.ini"), {fakeRoot}, &reason));
        // Without a protected folder the ordinary rules apply, as before.
        QVERIFY(IniValidator::isSafeTargetPath(odd + QStringLiteral("/GameSettings.ini"), {}, &reason));
    }

    void settingsFolderRecognition()
    {
        // Any user name, drive, OneDrive or redirected Documents; no path is hard-coded.
        for (const QString &docs : {QStringLiteral("C:/Users/Some Player/Documents"), QStringLiteral("D:/Users/J\u00f6s\u00e9 \u6e2c\u8a66/OneDrive/Documents"),
                                    QStringLiteral("E:/Redirected Docs"), QStringLiteral("C:\\Users\\Bob\\Documents")}) {
            const QString root = docs + QStringLiteral("/My Games/Rainbow Six - Siege");
            QVERIFY2(ConfigDiscovery::isSettingsFolder(root), qPrintable(root));
            QVERIFY(ConfigDiscovery::isSettingsFolder(root + QStringLiteral("/1234abcd")));
            QVERIFY(ConfigDiscovery::isProfileSettingsFile(root + QStringLiteral("/1234abcd/GameSettings.ini")));
            QVERIFY(ConfigDiscovery::isProfileSettingsFile(root.toLower() + QStringLiteral("/1234abcd/gamesettings.ini")));
            QVERIFY(!ConfigDiscovery::isProfileSettingsFile(root + QStringLiteral("/GameSettings.ini")));          // not in a profile folder
            QVERIFY(!ConfigDiscovery::isProfileSettingsFile(root + QStringLiteral("/a/b/GameSettings.ini")));      // too deep
            QVERIFY(!ConfigDiscovery::isProfileSettingsFile(root + QStringLiteral("/1234abcd/Other.ini")));
            QVERIFY(!ConfigDiscovery::isSettingsFolder(docs + QStringLiteral("/My Games")));
        }
        QVERIFY(!ConfigDiscovery::isSettingsFolder(QStringLiteral("C:/Program Files (x86)/Ubisoft/Ubisoft Game Launcher/games/Tom Clancy's Rainbow Six Siege")));
        QVERIFY(!ConfigDiscovery::isSettingsFolder(QStringLiteral("C:/Games/Rainbow Six - Siege"))); // not under My Games
        QVERIFY(!ConfigDiscovery::isSettingsFolder(QString()));
    }

    void windowsWriteErrorsAreExplained()
    {
#ifdef Q_OS_WIN
        const QByteArray ini = representativeIni();
        const QString root = m_tmp.filePath(QStringLiteral("perm/Users/Player/Documents/My Games/Rainbow Six - Siege"));
        const QString a = root + QStringLiteral("/p-a/GameSettings.ini");
        const QString b = root + QStringLiteral("/p-b/GameSettings.ini");
        writeFile(a, ini);
        writeFile(b, ini);
        const auto values = IniDiff::valuesOf(IniDocument::fromText(QStringLiteral("[INPUT]\nMouseYawSensitivity=22\n")));
        BackupManager backups(m_tmp.filePath(QStringLiteral("perm-backups.json")), m_tmp.filePath(QStringLiteral("perm-backups")));
        ApplyEngine engine(&backups, m_tmp.filePath(QStringLiteral("perm-journal")));
        ApplyOptions opt;

        // 1. File in use: another program (like the running game) holds it open without sharing writes.
        HANDLE h = CreateFileW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(b).utf16()), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        QVERIFY(h != INVALID_HANDLE_VALUE);
        ApplyPlan plan = ApplyEngine::plan(values, {a, b}, opt);
        for (const auto &t : plan.targets)
            QVERIFY2(t.ok, qPrintable(t.error)); // readable, so the preview works
        ApplyResult res = engine.execute(plan, opt);
        CloseHandle(h);
        QVERIFY(!res.success);
        QCOMPARE(res.files[1].status, ApplyFileResult::Status::Failed);
        QVERIFY2(res.files[1].message.contains(QStringLiteral("is in use")), qPrintable(res.files[1].message));
        qInfo("in use -> %s", qPrintable(res.files[1].message));
        QVERIFY2(res.message.contains(QStringLiteral("Nothing was changed")), qPrintable(res.message));
        QCOMPARE(readFile(a), ini); // checked before anything was written
        QCOMPARE(readFile(b), ini);
        QVERIFY(backups.entriesFor(a).isEmpty()); // and before anything was backed up

        // 2. Access denied by Windows permissions: deny this account write access to the profile folder.
        const QString dir = QDir::toNativeSeparators(QFileInfo(a).absolutePath());
        const QString account = qEnvironmentVariable("USERDOMAIN") + QLatin1Char('\\') + qEnvironmentVariable("USERNAME");
        const int deny = QProcess::execute(QStringLiteral("icacls"), {dir, QStringLiteral("/deny"), account + QStringLiteral(":(OI)(CI)(WD,AD,WEA,WA)"), QStringLiteral("/Q")});
        if (deny == 0) {
            plan = ApplyEngine::plan(values, {a}, opt);
            for (const auto &t : plan.targets)
                QVERIFY2(t.ok, qPrintable(t.error));
            res = engine.execute(plan, opt);
            QProcess::execute(QStringLiteral("icacls"), {dir, QStringLiteral("/remove:d"), account, QStringLiteral("/T"), QStringLiteral("/Q")});
            QVERIFY(!res.success);
            const QString msg = res.files[0].message;
            qInfo("access denied -> %s", qPrintable(msg));
            QVERIFY2(msg.contains(QStringLiteral("denied")) || msg.contains(QStringLiteral("Controlled folder access")), qPrintable(msg));
            QVERIFY2(res.message.contains(QStringLiteral("Nothing was changed")), qPrintable(res.message));
            QCOMPARE(readFile(a), ini);
            // With the permission restored the same apply succeeds and is verified.
            plan = ApplyEngine::plan(values, {a}, opt);
            res = engine.execute(plan, opt);
            QVERIFY2(res.success, qPrintable(res.message));
            QVERIFY(QString::fromUtf8(readFile(a)).contains(QStringLiteral("MouseYawSensitivity=22\r\n")));
        } else {
            qWarning("icacls not available (%d): access-denied scenario not run", deny);
        }

        // 3. Explanations for other Windows errors.
        using CFA = fileutil::ControlledFolderAccess;
        QVERIFY(fileutil::explainWriteError(b, ERROR_ACCESS_DENIED, CFA::Block).contains(QStringLiteral("Controlled folder access")));
        QVERIFY(fileutil::explainWriteError(b, ERROR_ACCESS_DENIED, CFA::Off).contains(QStringLiteral("denied")));
        QVERIFY(fileutil::explainWriteError(b, ERROR_SHARING_VIOLATION, CFA::Unknown).contains(QStringLiteral("in use")));
        QVERIFY(fileutil::explainWriteError(b, ERROR_DISK_FULL, CFA::Unknown).contains(QStringLiteral("full")));
        QVERIFY(fileutil::setReadOnly(b, true));
        QVERIFY(fileutil::explainWriteError(b, ERROR_ACCESS_DENIED, CFA::Off).contains(QStringLiteral("read-only")));
        QString why;
        QVERIFY(!fileutil::checkWritable(b, &why));            // read-only attribute is reported...
        QVERIFY(fileutil::checkWritable(b, &why, true));       // ...unless the caller will clear it
        fileutil::setReadOnly(b, false);
        QVERIFY2(fileutil::checkWritable(b, &why), qPrintable(why));
#else
        QSKIP("Windows only");
#endif
    }

    void applyDetectsChangesAfterPreview()
    {
        const QString root = makeTargets(QStringLiteral("race"), 1);
        const QString path = ConfigDiscovery::scanFolder(root, 1, true).first().filePath;
        ApplyOptions opt;
        const ApplyPlan plan = ApplyEngine::plan(IniDiff::valuesOf(IniDocument::fromText(QStringLiteral("[INPUT]\nMouseYawSensitivity=41\n"))), {path}, opt);
        writeFile(path, QByteArray(kSampleIni) + "Extra=1\r\n"); // game rewrote the file
        BackupManager backups(m_tmp.filePath(QStringLiteral("r.json")), m_tmp.filePath(QStringLiteral("r-b")));
        ApplyEngine engine(&backups, m_tmp.filePath(QStringLiteral("r-j")));
        QVERIFY(!engine.execute(plan, opt).success);
        QVERIFY(!QString::fromUtf8(readFile(path)).contains(QStringLiteral("MouseYawSensitivity=41")));
    }

    void journalRecovery()
    {
        const QString root = makeTargets(QStringLiteral("journal"), 1);
        const QString path = ConfigDiscovery::scanFolder(root, 1, true).first().filePath;
        BackupManager backups(m_tmp.filePath(QStringLiteral("j.json")), m_tmp.filePath(QStringLiteral("j-b")));
        const auto entry = backups.createFromFile(path, QStringLiteral("test"), nullptr);
        QVERIFY(entry.has_value());
        writeFile(path, "[INPUT]\r\nMouseYawSensitivity=99\r\n"); // simulate a half-finished apply
        const QString journalDir = m_tmp.filePath(QStringLiteral("j-j"));
        QDir().mkpath(journalDir);
        const QJsonObject journal{{QStringLiteral("id"), QStringLiteral("tx1")},
                                  {QStringLiteral("created"), QDateTime::currentDateTime().toString(Qt::ISODate)},
                                  {QStringLiteral("files"), QJsonArray{QJsonObject{{QStringLiteral("path"), path},
                                                                                    {QStringLiteral("backupId"), entry->id},
                                                                                    {QStringLiteral("originalSha256"), entry->sha256}}}}};
        writeFile(journalDir + QStringLiteral("/tx1.json"), QJsonDocument(journal).toJson());
        ApplyEngine engine(&backups, journalDir);
        const auto pending = engine.pendingTransactions();
        QCOMPARE(pending.size(), 1);
        QStringList report;
        QVERIFY(engine.recover(pending.first(), &report));
        QCOMPARE(readFile(path), QByteArray(kSampleIni));
        QCOMPARE(engine.pendingTransactions().size(), 0);
    }

    void backupPruneAndPersistence()
    {
        const QString root = makeTargets(QStringLiteral("prune"), 1);
        const QString path = ConfigDiscovery::scanFolder(root, 1, true).first().filePath;
        const QString index = m_tmp.filePath(QStringLiteral("p.json"));
        {
            BackupManager b(index, m_tmp.filePath(QStringLiteral("p-b")));
            for (int i = 0; i < 5; ++i)
                QVERIFY(b.createFromFile(path, QStringLiteral("t%1").arg(i), nullptr).has_value());
            QCOMPARE(b.entriesFor(path).size(), 5);
            QCOMPARE(b.prune(2), 3);
        }
        BackupManager reloaded(index, m_tmp.filePath(QStringLiteral("p-b")));
        QCOMPARE(reloaded.entriesFor(path).size(), 2);
    }

    // ---------------------------------------------------------------- Sensitivity maths
    void sensitivityFormulas()
    {
        QCOMPARE(sens::effectiveFactor(50, 0.02), 1.0); // Ubisoft neutral
        QVERIFY(std::abs(sens::cmPer360(800, 10, 0.02) - 19.949) < 0.01);
        QVERIFY(std::abs(sens::cmPer360(400, 90, 0.002) - sens::cmPer360(400, 9, 0.02)) < 1e-9);
        QVERIFY(std::abs(sens::cmPer360(1600, 10, 0.02) * 2 - sens::cmPer360(800, 10, 0.02)) < 1e-9);
        QVERIFY(std::abs(sens::speedRatio(800, 10, 0.02, 800, 11, 0.02) - 1.1) < 1e-12);
        QVERIFY(std::abs(sens::horizontalFov(60, 16.0 / 9.0) - 91.49) < 0.05);
        QCOMPARE(aspectRatioValue(QStringLiteral("16:10")), 1.6);
    }

    void multiplierReferenceCases()
    {
        for (const auto &c : MultiplierCalculator::referenceCases()) {
            const auto r = MultiplierCalculator::calculate(c.input);
            QVERIFY2(r.ok, qPrintable(c.description + QStringLiteral(": ") + r.error));
            QVERIFY2(std::abs(r.exact - c.expected) <= c.tolerance,
                     qPrintable(QStringLiteral("%1 expected %2 got %3").arg(c.description).arg(c.expected, 0, 'f', 8).arg(r.exact, 0, 'f', 8)));
        }
        MultiplierCalculator::Input in;
        in.dpi = 800; in.horizontal = 10; in.vertical = 10; in.multiplier = 0.02;
        in.mode = MultiplierCalculator::Mode::KeepFeelNewSlider; in.targetSlider = 50;
        const auto r = MultiplierCalculator::calculate(in);
        QVERIFY(std::abs(r.speedChangePercent) < 0.01); // same feel
        QVERIFY(std::abs(r.cmAfter - r.cmBefore) < 0.01);
        in.targetSlider = 0;
        QVERIFY(!MultiplierCalculator::calculate(in).ok);
    }

    void generatorIsDeterministicAndDirectional()
    {
        SensitivityProfile base;
        base.dpi = 800; base.horizontal = 10; base.vertical = 10; base.multiplier = 0.02;
        base.adsScopes[0] = 50;
        GenerationRequest req;
        req.base = base;
        req.direction = Direction::SlightlyFaster;
        req.strength = Strength::Small;
        const auto a = SensitivityGenerator::generate(req);
        const auto b = SensitivityGenerator::generate(req);
        QVERIFY2(a.ok, qPrintable(a.error));
        QCOMPARE(a.generated.toJson(), b.generated.toJson()); // deterministic
        QVERIFY(std::abs(a.targetPercent - 5.0) < 1e-9);
        QVERIFY(std::abs(a.achievedPercent - 5.0) < 0.01); // first strategy = exact multiplier
        QVERIFY(a.newCm < a.originalCm);                     // faster = less distance

        req.direction = Direction::Slower;
        req.strength = Strength::Moderate;
        for (int v = 0; v < 6; ++v) {
            req.variant = v;
            const auto r = SensitivityGenerator::generate(req);
            QVERIFY2(r.ok, qPrintable(r.error));
            QVERIFY(r.achievedPercent < 0);
            QVERIFY(std::abs(r.achievedPercent - (-20.0)) <= 10.0);
            QVERIFY(*r.generated.horizontal >= 1 && *r.generated.horizontal <= 100);
            QVERIFY(*r.generated.vertical >= 1 && *r.generated.vertical <= 100);
            QVERIFY(*r.generated.multiplier > 0);
        }
        QVERIFY(SensitivityGenerator::generate(req).variantCount >= 3);

        // Similar: same speed, different expression
        req.direction = Direction::Similar;
        req.variant = 0;
        const auto s = SensitivityGenerator::generate(req);
        QVERIFY2(s.ok, qPrintable(s.error));
        QVERIFY(std::abs(s.achievedPercent) < 0.05);

        // Keep ADS speed: ADS slider compensates the hipfire change
        req.direction = Direction::Faster;
        req.strength = Strength::Moderate;
        req.adsMode = AdsMode::KeepAdsSpeed;
        const auto k = SensitivityGenerator::generate(req);
        QVERIFY(k.ok);
        QVERIFY(*k.generated.adsScopes[0] < 50);

        // Invalid input
        GenerationRequest bad;
        bad.base.dpi = 800;
        QVERIFY(!SensitivityGenerator::generate(bad).ok);
    }

    void profileIniRoundTrip()
    {
        SensitivityProfile p;
        p.horizontal = 12; p.vertical = 11; p.multiplier = 0.0035;
        p.adsScopes[0] = 35; p.adsScopes[3] = 61;
        IniDocument doc = IniDocument::fromBytes(kSampleIni);
        for (const auto &v : p.toIniValues())
            doc.setValue(v.section, v.key, v.value);
        const auto back = SensitivityProfile::fromIni(doc);
        QCOMPARE(*back.horizontal, 12.0);
        QCOMPARE(*back.vertical, 11.0);
        QCOMPARE(*back.multiplier, 0.0035);
        QCOMPARE(*back.adsScopes[3], 61.0);
        QCOMPARE(back.adsUseSpecific.value(), true);
        QVERIFY(p.toIniSnippet().contains(QStringLiteral("MouseSensitivityMultiplierUnit=0.003500")));
        QCOMPARE(SensitivityProfile::fromJson(p.toJson()).toJson(), p.toJson());
    }

    // ---------------------------------------------------------------- Presets
    void presetImportFormats()
    {
        const auto ini = PresetImporter::fromIni(IniDocument::fromBytes(kSampleIni), QStringLiteral("ini"));
        QVERIFY(ini.ok());
        QCOMPARE(*ini.presets.first().settings.horizontal, 10.0);

        const auto txt = PresetImporter::fromText(QStringLiteral("DPI: 400\nHorizontal: 12\nVertical = 11\nMultiplier 0.02\nADS 1x: 35\nFOV: 84\nAspect ratio: 4:3\nwhatever line"), QStringLiteral("t"));
        QVERIFY2(txt.ok(), qPrintable(txt.error));
        const auto &tp = txt.presets.first().settings;
        QCOMPARE(*tp.dpi, 400);
        QCOMPARE(*tp.horizontal, 12.0);
        QCOMPARE(*tp.vertical, 11.0);
        QCOMPARE(*tp.multiplier, 0.02);
        QCOMPARE(*tp.adsScopes[0], 35.0);
        QCOMPARE(*tp.fov, 84.0);
        QCOMPARE(tp.aspectRatio, QStringLiteral("4:3"));
        QVERIFY(txt.ignored.contains(QStringLiteral("whatever line")));

        const auto combined = PresetImporter::fromText(QStringLiteral("sens 10/12\ndpi 800"), QStringLiteral("c"));
        QVERIFY(combined.ok());
        QCOMPARE(*combined.presets.first().settings.vertical, 12.0);

        const auto json = PresetImporter::fromJson(kGenericJson, QStringLiteral("j"));
        QVERIFY2(json.ok(), qPrintable(json.error));
        QCOMPARE(json.presets.first().name, QStringLiteral("Mine"));
        QCOMPARE(*json.presets.first().settings.dpi, 1600);
        QCOMPARE(*json.presets.first().settings.multiplier, 0.01);

        QVERIFY(!PresetImporter::fromText(QStringLiteral("hello world"), QStringLiteral("x")).ok());
    }

    void presetStorePersistence()
    {
        const QString file = m_tmp.filePath(QStringLiteral("presets-test.json"));
        {
            PresetStore store(file);
            QVERIFY(store.load());
            Preset p;
            p.name = QStringLiteral("Comp");
            p.category = QStringLiteral("Ranked");
            p.tags = {QStringLiteral("main")};
            p.settings.dpi = 800;
            p.settings.horizontal = 9;
            const Preset added = store.add(p);
            QVERIFY(store.duplicate(added.id).has_value());
            store.setFavorite(added.id, true);
            store.markUsed(added.id);
            QCOMPARE(store.presets().size(), 2);
            QCOMPARE(store.categories(), QStringList{QStringLiteral("Ranked")});
            QVERIFY(PresetStore::exportPresets(store.presets(), m_tmp.filePath(QStringLiteral("export.r6preset")), nullptr));
        }
        PresetStore reloaded(file);
        QVERIFY(reloaded.load());
        QCOMPARE(reloaded.presets().size(), 2);
        QVERIFY(reloaded.presets().first().favorite);
        QCOMPARE(reloaded.recent(5).size(), 1);
        const auto imported = PresetImporter::importFile(m_tmp.filePath(QStringLiteral("export.r6preset")));
        QVERIFY(imported.ok());
        QCOMPARE(imported.presets.size(), 2);
    }

    // ---------------------------------------------------------------- Pro database
    void proDatabaseIsSourcedAndExtensible()
    {
        ProDatabase db;
        const QString bundled = QStringLiteral(R6_SOURCE_DIR) + QStringLiteral("/data/pro_players/pro_players.json");
        const QString extraDir = m_tmp.filePath(QStringLiteral("pro-extra"));
        QDir().mkpath(extraDir);
        writeFile(extraDir + QStringLiteral("/more.json"), kExtraProJson);
        db.load(bundled, {extraDir}, m_tmp.filePath(QStringLiteral("community.json")));
        QVERIFY2(db.loadErrors().isEmpty(), qPrintable(db.loadErrors().join(QLatin1Char('\n'))));
        QVERIFY(db.players().size() >= 40);
        for (const ProPlayer &p : db.players()) {
            QVERIFY2(!p.sourceUrl.isEmpty(), qPrintable(p.name));
            QVERIFY2(p.lastVerified.isValid(), qPrintable(p.name));
            QVERIFY(p.verification == QLatin1String("sourced") || p.verification == QLatin1String("unverified"));
            QVERIFY2(p.plausible(), qPrintable(p.name)); // a bad published value must not reach "Apply to INI"
        }
        QVERIFY(db.find(QStringLiteral("test-player")) != nullptr); // added without rebuilding
        const ProPlayer *shaiiko = db.find(QStringLiteral("shaiiko-g2-esports"));
        QVERIFY(shaiiko);
        QCOMPARE(*shaiiko->settings.dpi, 400);
        QVERIFY(shaiiko->cmPer360().has_value());

        // Changes the maker made without an update: one player gone, one added, neither editable.
        ProPlayer extra;
        extra.id = QStringLiteral("pro:web-1");
        extra.name = QStringLiteral("Extra");
        const auto before = db.players().size();
        db.applyRemote({QStringLiteral("test-player"), QStringLiteral("nobody")}, {extra});
        QCOMPARE(db.players().size(), before);
        QVERIFY(!db.find(QStringLiteral("test-player")));
        QVERIFY(!db.find(QStringLiteral("pro:web-1"))->canEdit());

        ProPlayer mine;
        mine.name = QStringLiteral("My Friend");
        mine.settings.dpi = 400;
        QString err;
        QVERIFY2(db.addOrUpdateCommunity(mine, &err), qPrintable(err));
        ProDatabase again;
        again.load(bundled, {}, m_tmp.filePath(QStringLiteral("community.json")));
        bool found = false;
        for (const ProPlayer &p : again.players())
            found |= p.userAdded && p.name == QLatin1String("My Friend") && p.verification == QLatin1String("community");
        QVERIFY(found);
    }

    void creatorAndOwnProfiles()
    {
        QString err;
        // Folder layout: shipped creators, own players and recommended.
        const QString root = m_tmp.filePath(QStringLiteral("profiles-test"));
        const QString creators = root + QStringLiteral("/bundled/creators");
        const QString own = root + QStringLiteral("/user/players");
        const QString recBundled = root + QStringLiteral("/bundled/recommended");
        const QString recUser = root + QStringLiteral("/user/recommended");
        const QString overrides = root + QStringLiteral("/user/overrides.json");
        writeFile(creators + QStringLiteral("/buddy.ini"), kSampleIni);
        writeFile(creators + QStringLiteral("/buddy.meta.json"), kBuddyMeta);
        writeFile(recBundled + QStringLiteral("/allround.ini"), kSampleIni);
        QDir().mkpath(own);
        QDir().mkpath(recUser);

        const QString bundledPros = QStringLiteral(R6_SOURCE_DIR) + QStringLiteral("/data/pro_players/pro_players.json");
        const QByteArray prosBefore = readFile(bundledPros);
        const QString community = root + QStringLiteral("/user/community.json");
        const QList<ProDatabase::Folder> folders{{creators, profilecat::Creator}, {own, profilecat::Custom, true},
                                                 {recBundled, profilecat::Recommended}, {recUser, profilecat::Recommended, true}};
        ProDatabase db;
        db.load(bundledPros, {}, community);
        const int proCount = db.count(profilecat::Pro);
        db.loadFolders(folders, overrides);
        QCOMPARE(db.count(profilecat::Pro), proCount); // creators never touch the professional list
        QCOMPARE(db.count(profilecat::Creator), 1);
        QCOMPARE(db.recommended().size(), 1);

        const ProPlayer *buddy = db.find(QStringLiteral("creator:buddy"));
        QVERIFY(buddy);
        QCOMPARE(buddy->name, QStringLiteral("Buddy"));   // from the sidecar
        QCOMPARE(*buddy->settings.dpi, 800);              // sidecar supplies DPI
        QCOMPARE(*buddy->settings.horizontal, 10.0);      // from the INI
        QCOMPARE(buddy->resolution, QStringLiteral("1920x1080"));
        QVERIFY(!buddy->deletable);                       // bundled file
        QVERIFY(!buddy->canEdit());                       // other people's settings are read-only
        QVERIFY(buddy->iniValues().size() > buddy->settings.toIniValues().size()); // the whole file can be used
        const ProPlayer *rec = db.find(QStringLiteral("recommended:allround"));
        QVERIFY(rec);
        QCOMPARE(rec->category, profilecat::Recommended);
        QCOMPARE(rec->verification, QStringLiteral("recommended"));
        for (const ProPlayer &p : db.players())
            QVERIFY(p.category != profilecat::Recommended); // recommended is kept separate

        // Adding a player with the same file name gets its own stable id in the user folder.
        const QString source = root + QStringLiteral("/incoming/buddy.ini");
        writeFile(source, kSampleIni);
        const auto added = db.addProfileFromFile(source, profilecat::Custom, QStringLiteral("Buddy Two"), QStringLiteral("New"), 1600, own, &err);
        QVERIFY2(added.has_value(), qPrintable(err));
        QCOMPARE(added->id, QStringLiteral("custom:user-buddy-two"));
        QVERIFY(added->deletable);
        QCOMPARE(*added->settings.dpi, 1600);
        QVERIFY(QFile::exists(added->filePath));
        QVERIFY(QFile::exists(source)); // the imported file is copied, never moved

        // Pros and creators can't be changed, only what the user added.
        const ProfileOverride edit{QStringLiteral("Renamed"), QStringLiteral("Edited"), 400};
        QVERIFY(!db.setOverride(QStringLiteral("creator:buddy"), edit, &err));
        QVERIFY(!db.setOverride(db.players().first().id, edit, &err));
        QCOMPARE(db.find(QStringLiteral("creator:buddy"))->name, QStringLiteral("Buddy"));
        QVERIFY2(db.setOverride(added->id, edit, &err), qPrintable(err));
        QCOMPARE(db.find(added->id)->name, QStringLiteral("Renamed"));
        // Changes that an older version stored for a creator are ignored.
        QByteArray stored = readFile(overrides);
        writeFile(overrides, stored.replace("custom:user-buddy-two\"", "creator:buddy\": {\"name\": \"Hacked\"}, \"custom:user-buddy-two\""));
        // A player in the user's file can't take the place of a pro either.
        const ProPlayer pro = db.players().first();
        writeFile(community, QByteArray("{\"players\":[{\"id\":\"") + pro.id.toUtf8() + "\",\"name\":\"Hacked\",\"dpi\":1}]}");

        // Everything survives a restart.
        ProDatabase again;
        again.load(bundledPros, {}, community);
        again.loadFolders(folders, overrides);
        QCOMPARE(again.count(profilecat::Creator), 1);
        QCOMPARE(again.count(profilecat::Custom), 1);
        QCOMPARE(again.find(pro.id)->name, pro.name);
        QCOMPARE(again.find(QStringLiteral("creator:buddy"))->name, QStringLiteral("Buddy"));
        QCOMPARE(again.find(QStringLiteral("custom:user-buddy-two"))->name, QStringLiteral("Renamed"));
        QCOMPARE(*again.find(QStringLiteral("custom:user-buddy-two"))->settings.dpi, 400);
        QVERIFY(again.find(QStringLiteral("custom:user-buddy-two"))->iniValues().size() > buddy->settings.toIniValues().size());

        // Only user-folder profiles can be deleted.
        QVERIFY(!again.removeProfileFile(QStringLiteral("creator:buddy"), &err));
        QVERIFY(QFile::exists(creators + QStringLiteral("/buddy.ini")));
        const QString addedFile = again.find(QStringLiteral("custom:user-buddy-two"))->filePath;
        QVERIFY2(again.removeProfileFile(QStringLiteral("custom:user-buddy-two"), &err), qPrintable(err));
        QVERIFY(!QFile::exists(addedFile));
        QCOMPARE(again.count(profilecat::Custom), 0);

        QCOMPARE(readFile(bundledPros), prosBefore); // the professional database file is never written

        // The friends group of older versions is gone; players saved in it count as added by the user.
        const ProPlayer old = ProPlayer::fromJson({{QStringLiteral("name"), QStringLiteral("Old")}, {QStringLiteral("category"), QStringLiteral("friend")}});
        QCOMPARE(old.category, profilecat::Custom);
    }

    void bundledCreators()
    {
        QString err;
        const QList<ProPlayer> list = ProDatabase::parseProfileFile(QStringLiteral(R6_SOURCE_DIR) + QStringLiteral("/data/creators/creators.json"), profilecat::Creator, &err);
        QVERIFY2(list.size() > 50, qPrintable(err));
        ProDatabase db;
        db.load(QStringLiteral(R6_SOURCE_DIR) + QStringLiteral("/data/pro_players/pro_players.json"), {}, QString());
        QSet<QString> ids;
        for (const ProPlayer &p : list) {
            QVERIFY2(!ids.contains(p.id), qPrintable(p.id));
            ids.insert(p.id);
            QVERIFY2(p.isSourced() && !p.sourceName.isEmpty(), qPrintable(p.name));
            QVERIFY2(p.alsoPro.isEmpty() || db.find(p.alsoPro), qPrintable(p.alsoPro));
        }
        const auto jynxzi = std::find_if(list.begin(), list.end(), [](const ProPlayer &p) { return p.name == QLatin1String("Jynxzi"); });
        QVERIFY(jynxzi != list.end());
        const auto creator = [&](const QString &id) { return std::find_if(list.begin(), list.end(), [&](const ProPlayer &p) { return p.id == id; }); };
        // These play professionally: among the pros only, each once, complete enough to use.
        QSet<QString> moved;
        for (const ProPlayer &p : db.players())
            for (const QString &old : p.was) {
                QVERIFY2(creator(old) == list.end(), qPrintable(old));
                QVERIFY2(p.category == profilecat::Pro && p.settings.dpi && p.settings.vertical && p.settings.multiplier && p.settings.adsScopes[0], qPrintable(p.name));
                QVERIFY2(!moved.contains(p.name), qPrintable(p.name));
                moved.insert(p.name);
            }
        QCOMPARE(moved.size(), 10);
        QVERIFY(creator(QStringLiteral("creator:reaz")) != list.end());
        // Curb: a whole settings file, without anything about one PC and with no setting twice.
        const auto curb = creator(QStringLiteral("creator:curb"));
        QVERIFY(curb != list.end());
        QCOMPARE(curb->settings.horizontal.value_or(0), 73.0);
        QVERIFY(curb->game.size() > 100);
        QSet<QString> keys;
        for (const IniValue &v : curb->iniValues()) {
            QVERIFY2(categorize(v.section, v.key) != Category::System && !v.key.startsWith(QLatin1String("Audio")), qPrintable(v.key));
            QVERIFY2(!keys.contains(v.key.toLower()), qPrintable(v.key));
            keys.insert(v.key.toLower());
        }
        QVERIFY(jynxzi->usesController()); // plays with a controller: the mouse sliders stay out of it
        for (const IniValue &v : jynxzi->iniValues())
            QVERIFY(!v.key.startsWith(QLatin1String("Mouse")) && !v.key.startsWith(QLatin1String("ADSMouse")));
    }

    void presetKeepsWholeFile()
    {
        const auto doc = IniDocument::fromBytes(readFile(QStringLiteral(R6_SOURCE_DIR) + QStringLiteral("/tests/data/GameSettings_v2_sample.ini")));
        const PresetImportResult r = PresetImporter::fromIni(doc, QStringLiteral("Mine"));
        QVERIFY(r.ok());
        Preset p = r.presets.first();
        QVERIFY(p.game.size() > 40);
        auto value = [](const QList<IniValue> &list, const QString &key) {
            QStringList found;
            for (const IniValue &v : list)
                if (v.key == key)
                    found << v.value;
            return found;
        };
        for (const IniValue &v : p.game)
            QVERIFY2(categorize(v.section, v.key) != Category::System, qPrintable(v.key)); // nothing about this one PC
        QCOMPARE(value(p.iniValues(), QStringLiteral("YawSensitivity")), QStringList{QStringLiteral("50")});
        // Saved, shared as a file and read back, then changed: the change wins and nothing else is lost.
        const QString file = m_tmp.filePath(QStringLiteral("whole.r6preset"));
        QString err;
        QVERIFY2(PresetStore::exportPresets({p}, file, &err), qPrintable(err));
        const PresetImportResult back = PresetImporter::importFile(file);
        QVERIFY(back.ok());
        Preset q = back.presets.first();
        QCOMPARE(q.game.size(), p.game.size());
        q.settings.horizontal = 33;
        QCOMPARE(value(q.iniValues(), keys::Yaw), QStringList{QStringLiteral("33")});
        // A shared file can't smuggle in extra lines.
        QCOMPARE(iniValuesFromJson({{QStringLiteral("INPUT/A"), QStringLiteral("1\n[READ_ONLY]\nB=2")}, {QStringLiteral("INPUT/C"), QStringLiteral("1")}}).size(), 1);
    }

    void olderDataMigratesSafely()
    {
        // Settings from 1.0: no custom themes / categories. Everything loads, nothing is lost.
        const QString file = m_tmp.filePath(QStringLiteral("migrate/settings.json"));
        writeFile(file, kOldSettingsJson);
        AppSettings s(file);
        QVERIFY(s.load());
        QCOMPARE(s.appearance.themeId, QStringLiteral("luxury"));
        QCOMPARE(s.appearance.overrides.value(QStringLiteral("primaryAccent")), QStringLiteral("#12ab34"));
        QVERIFY(s.appearance.customThemes.isEmpty());
        QVERIFY(s.appearance.customThemeId.isEmpty());
        QCOMPARE(*s.activeProfile.dpi, 800);
        QCOMPARE(s.favoritePros, QStringList{QStringLiteral("shaiiko-g2-esports")});
        s.startTab = 10; // the newest tabs have the highest numbers
        s.lastTab = 9;
        QVERIFY(s.save());
        AppSettings re(file);
        QVERIFY(re.load());
        QCOMPARE(re.startTab, 10);
        QCOMPARE(re.lastTab, 9);
        QCOMPARE(re.appearance.themeId, QStringLiteral("luxury"));
        QCOMPARE(*re.activeProfile.dpi, 800);

        // Community players saved by 1.0 have no category: they become "community", still editable.
        const QString community = m_tmp.filePath(QStringLiteral("migrate/community.json"));
        writeFile(community, kOldCommunityJson);
        ProDatabase db;
        db.load(QStringLiteral(R6_SOURCE_DIR) + QStringLiteral("/data/pro_players/pro_players.json"), {}, community);
        const ProPlayer *old = db.find(QStringLiteral("community-old-friend"));
        QVERIFY(old);
        QCOMPARE(old->category, profilecat::Community);
        QVERIFY(old->userAdded);
        QCOMPARE(*old->settings.dpi, 400);
        QCOMPARE(db.count(profilecat::Community), 1);
    }

    // ---------------------------------------------------------------- Themes & settings
    void customThemesAndAccents()
    {
        // Derived roles follow the accent unless they are overridden themselves.
        const QColor pink(QStringLiteral("#ff4fa3"));
        Palette p = Palette::from(QStringLiteral("midnight"), {{QStringLiteral("primaryAccent"), pink.name()}});
        QCOMPARE(p[ColorRole::PrimaryAccent], pink);
        QCOMPARE(p[ColorRole::Progress], pink);
        QCOMPARE(p[ColorRole::Selection], pink);
        p = Palette::from(QStringLiteral("midnight"), {{QStringLiteral("primaryAccent"), pink.name()}, {roleKey(ColorRole::Progress), QStringLiteral("#00ff00")}});
        QCOMPARE(p[ColorRole::Progress], QColor(QStringLiteral("#00ff00")));
        QCOMPARE(p[ColorRole::Selection], pink);
        QVERIFY(Palette::from(QStringLiteral("daylight"), {}).isLight());
        QVERIFY(!Palette::from(QStringLiteral("midnight"), {}).isLight());

        // Accent presets requested: every family has three valid shades.
        QVERIFY(accentFamilies().size() >= 26);
        QStringList names;
        for (const AccentFamily &f : accentFamilies()) {
            QVERIFY2(f.light.isValid() && f.base.isValid() && f.deep.isValid(), qPrintable(f.name));
            names << f.name;
        }
        for (const char *n : {"Teal", "Turquoise", "Cyan", "Sky Blue", "Royal Blue", "Navy", "Purple", "Violet", "Lavender", "Pink", "Hot Pink", "Rose",
                              "Magenta", "Crimson", "Red", "Orange", "Amber", "Gold", "Yellow", "Lime", "Green", "Emerald", "Mint", "White", "Silver", "Gray"})
            QVERIFY2(names.contains(QString::fromLatin1(n)), n);

        // Custom themes survive a save / load and a preference reset.
        const QString file = m_tmp.filePath(QStringLiteral("custom-themes.json"));
        {
            AppSettings s(file);
            QVERIFY(s.load());
            CustomTheme t;
            t.id = QStringLiteral("custom-pink");
            t.name = QStringLiteral("Pink Night");
            t.base = QStringLiteral("luxury");
            t.overrides.insert(QStringLiteral("primaryAccent"), pink.name());
            s.appearance.customThemes.append(t);
            s.appearance.customThemeId = t.id;
            s.appearance.themeId = t.base;
            s.appearance.overrides = t.overrides;
            QVERIFY(s.save());
        }
        AppSettings s(file);
        QVERIFY(s.load());
        QCOMPARE(s.appearance.customThemes.size(), 1);
        const CustomTheme *t = s.appearance.findCustom(QStringLiteral("custom-pink"));
        QVERIFY(t);
        QCOMPARE(t->name, QStringLiteral("Pink Night"));
        QCOMPARE(t->base, QStringLiteral("luxury"));
        QCOMPARE(t->overrides.value(QStringLiteral("primaryAccent")), pink.name());
        QCOMPARE(s.appearance.customThemeId, QStringLiteral("custom-pink"));
        QCOMPARE(Palette::from(s.appearance)[ColorRole::PrimaryAccent], pink);
        s.resetPreferences();
        QCOMPARE(s.appearance.themeId, QStringLiteral("black_white"));
        QCOMPARE(s.appearance.customThemes.size(), 1); // saved themes are user data
        // A missing custom theme id is dropped on load instead of pointing nowhere.
        QJsonObject o = s.appearance.toJson();
        o.insert(QStringLiteral("customThemeId"), QStringLiteral("does-not-exist"));
        QVERIFY(AppearanceSettings::fromJson(o).customThemeId.isEmpty());
    }

    void themesAreCompleteAndStyleSheetBuilds()
    {
        QCOMPARE(builtinThemes().size(), 20);
        for (const ThemeDef &t : builtinThemes()) {
            for (int i = 0; i < kColorRoleCount; ++i)
                QVERIFY2(t.colors[i].isValid(), qPrintable(t.id + QStringLiteral(" role ") + roleKey(static_cast<ColorRole>(i))));
            AppearanceSettings s;
            s.themeId = t.id;
            const QString qss = buildStyleSheet(Palette::from(s), StyleOptions{});
            QVERIFY(qss.size() > 4000);
            QVERIFY(!qss.contains(QStringLiteral("@@")));
        }
    }

    void oldLookMovesToTheNewOneOnce()
    {
        auto load = [](const char *json) { return AppearanceSettings::fromJson(QJsonDocument::fromJson(json).object()); };
        // Never touched the old defaults: gets the new theme and square corners.
        AppearanceSettings a = load("{\"theme\":\"midnight\",\"radius\":14}");
        QCOMPARE(a.themeId, QStringLiteral("black_white"));
        QCOMPARE(a.roundness, 1);
        a = load("{\"look\":2,\"theme\":\"viper\",\"radius\":8}");
        QCOMPARE(a.themeId, QStringLiteral("black_white"));
        QCOMPARE(a.roundness, 1);
        // Own choices stay, with the old corner size on the new scale.
        a = load("{\"look\":2,\"theme\":\"midnight\",\"radius\":14}");
        QCOMPARE(a.themeId, QStringLiteral("midnight"));
        QCOMPARE(a.roundness, 51);
        a = load("{\"theme\":\"luxury\",\"radius\":28}");
        QCOMPARE(a.themeId, QStringLiteral("luxury"));
        QCOMPARE(a.roundness, 100);
        QCOMPARE(load("{\"look\":2,\"theme\":\"viper\",\"radius\":0}").roundness, 1);
        a = load("{\"theme\":\"midnight\",\"radius\":14,\"overrides\":{\"primaryAccent\":\"#ff00aa\"}}");
        QCOMPARE(a.themeId, QStringLiteral("midnight"));
        // Choosing the old theme again after the update is respected.
        a.overrides.clear();
        QCOMPARE(AppearanceSettings::fromJson(a.toJson()).themeId, QStringLiteral("midnight"));
        a.themeId = QStringLiteral("viper");
        a.roundness = 40;
        QCOMPARE(AppearanceSettings::fromJson(a.toJson()).themeId, QStringLiteral("viper"));
        QCOMPARE(AppearanceSettings::fromJson(a.toJson()).roundness, 40);
        // A fresh install starts black and white, and square.
        QCOMPARE(AppearanceSettings::fromJson({}).themeId, QStringLiteral("black_white"));
        QCOMPARE(AppearanceSettings::fromJson({}).roundness, 1);
    }

    void roundnessGoesFromSquareToRound()
    {
        QCOMPARE(cornerRadius(1, 28), 0.0);
        QCOMPARE(cornerRadius(100, 28), 28.0);
        QVERIFY(cornerRadius(50, 28) > cornerRadius(49, 28));
        // Out of range values stay inside the slider's range.
        QCOMPARE(AppearanceSettings::fromJson({{QStringLiteral("look"), 3}, {QStringLiteral("roundness"), 400}}).roundness, 100);
        QCOMPARE(AppearanceSettings::fromJson({{QStringLiteral("look"), 3}, {QStringLiteral("roundness"), -5}}).roundness, 1);
        const Palette p = Palette::from(AppearanceSettings{});
        StyleOptions square, round;
        round.roundness = 100;
        const QString squareCss = buildStyleSheet(p, square);
        for (const QString &part : squareCss.split(QStringLiteral("border-radius: ")).mid(1))
            QVERIFY2(part.startsWith(QStringLiteral("0px")) || part.startsWith(QStringLiteral("9px")), qPrintable(part.left(40))); // 9px: radio buttons
        QVERIFY(buildStyleSheet(p, round).contains(QStringLiteral("border-radius: 28px")));
    }

    void settingsHavePlainNames()
    {
        QCOMPARE(readableKey(QStringLiteral("ADSMouseSensitivity1x")), QStringLiteral("1.0x scope"));
        QCOMPARE(readableKey(QStringLiteral("DefaultFOV")), QStringLiteral("Field of view"));
        QCOMPARE(readableKey(QStringLiteral("AspectRatio")), QStringLiteral("Aspect ratio"));
        QCOMPARE(readableKey(QStringLiteral("VSync")), QStringLiteral("VSync"));
        QCOMPARE(readableValue(QStringLiteral("DefaultFOV"), QStringLiteral("84.000000")), QStringLiteral("84"));
    }

    void lastChangeIsDescribedAndSeenAsUndone()
    {
        const QString root = makeTargets(QStringLiteral("lastchange"), 2);
        QStringList paths;
        for (const auto &t : ConfigDiscovery::scanFolder(root, 1, true))
            paths << t.filePath;
        // The accounts differ, so each of them gets another set of changes.
        QByteArray other = readFile(paths[0]);
        other.replace("MouseYawSensitivity=10", "MouseYawSensitivity=14");
        QVERIFY(writeFile(paths[0], other));
        BackupManager backups(m_tmp.filePath(QStringLiteral("lc.json")), m_tmp.filePath(QStringLiteral("lc-b")));
        QVERIFY(!LastChange::find(backups));
        ApplyEngine engine(&backups, m_tmp.filePath(QStringLiteral("lc-journal")));
        ApplyOptions opt;
        const IniDocument wanted = IniDocument::fromText(QStringLiteral("[INPUT]\nMouseYawSensitivity=14\nMousePitchSensitivity=13\n"));
        QVERIFY(engine.execute(ApplyEngine::plan(IniDiff::valuesOf(wanted), paths, opt), opt).success);
        auto change = LastChange::find(backups);
        QVERIFY(change);
        QVERIFY(!change->undone);
        QCOMPARE(change->files.size(), 2);
        QCOMPARE(change->changes.size(), 2); // every setting once, also when only one account had it
        QVERIFY(change->summary().startsWith(QStringLiteral("2 settings changed, such as")));
        for (int i = 0; i < change->files.size(); ++i) {
            QString error;
            QVERIFY(writeFile(change->files[i], backups.readBackup(change->backupIds[i], &error)));
        }
        change = LastChange::find(backups);
        QVERIFY(change && change->undone);
    }

    void settingsPersistence()
    {
        const QString file = m_tmp.filePath(QStringLiteral("settings-test.json"));
        {
            AppSettings s(file);
            QVERIFY(s.load());
            s.appearance.themeId = QStringLiteral("luxury");
            s.appearance.overrides.insert(QStringLiteral("primaryAccent"), QStringLiteral("#ff00aa"));
            s.appearance.background.path = QStringLiteral("C:/bg.webp");
            s.appearance.background.blur = 12;
            s.appearance.background.mode = QStringLiteral("contain");
            s.activeProfile.dpi = 400;
            s.activeProfile.horizontal = 11;
            s.manualConfigDirs = {QStringLiteral("D:/configs")};
            s.favoritePros = {QStringLiteral("shaiiko-g2-esports")};
            s.mouseDpi = 1600;
            s.addRecentImport(QStringLiteral("C:/a.ini"), QStringLiteral("INI"));
            QVERIFY(s.save());
        }
        AppSettings s(file);
        QVERIFY(s.load());
        QCOMPARE(s.appearance.themeId, QStringLiteral("luxury"));
        QCOMPARE(s.appearance.overrides.value(QStringLiteral("primaryAccent")), QStringLiteral("#ff00aa"));
        QCOMPARE(Palette::from(s.appearance)[ColorRole::PrimaryAccent], QColor(QStringLiteral("#ff00aa")));
        QCOMPARE(s.appearance.background.blur, 12);
        QCOMPARE(s.appearance.background.mode, QStringLiteral("contain"));
        QCOMPARE(*s.activeProfile.dpi, 400);
        QCOMPARE(s.manualConfigDirs, QStringList{QStringLiteral("D:/configs")});
        QCOMPARE(s.recentImports.size(), 1);
        QCOMPARE(s.mouseDpi.value_or(0), 1600);
        s.resetPreferences();
        QCOMPARE(s.mouseDpi.value_or(0), 1600); // the mouse DPI is user data, kept by a reset
        QCOMPARE(s.appearance.themeId, QStringLiteral("black_white"));
        QCOMPARE(*s.activeProfile.dpi, 400); // profile survives a preference reset
        QCOMPARE(s.favoritePros.size(), 1);
    }

    void backgroundImageFormatsSupported()
    {
        const QList<QByteArray> formats = QImageReader::supportedImageFormats();
        QVERIFY(formats.contains("png"));
        QVERIFY(formats.contains("jpg"));
        QVERIFY(formats.contains("jpeg"));
        QVERIFY2(formats.contains("webp"), "Qt image-formats plugin (qwebp) not available");
        QImage img(64, 48, QImage::Format_ARGB32);
        img.fill(Qt::darkCyan);
        const QString webp = m_tmp.filePath(QStringLiteral("bg.webp"));
        QVERIFY(img.save(webp, "WEBP"));
        QImageReader reader(webp);
        const QImage back = reader.read();
        QVERIFY2(!back.isNull(), qPrintable(reader.errorString()));
        QCOMPARE(back.size(), QSize(64, 48));
    }
};

QTEST_GUILESS_MAIN(CoreTests)
#include "test_main.moc"
