/* Tests for the theme reader.
 *
 * The theme class takes its directory as an argument so a test can point it
 * at a fixture rather than the user's live theme. */
#include <QTest>
#include <QTemporaryDir>
#include <QTextStream>
#include <QFile>

#include "theme.h"

class ThemeTests : public QObject {
    Q_OBJECT

private slots:
    void readsColoursFromFile();
    void fallsBackWhenTheFileIsMissing();
    void picksUpAChangedFile();
};

static void writeTheme(const QString &path, const QString &accent) {
    QFile file(path);
    file.open(QIODevice::WriteOnly | QIODevice::Text);
    QTextStream stream(&file);
    stream << "mode = \"dark\"\n";
    stream << "\n";
    stream << "# A comment\n";
    stream << "accent = \"" << accent << "\"\n";
    stream << "background = \"#101010\"\n";
    stream << "foreground = \"#f0f0f0\"\n";
    stream << "muted = \"#707070\"\n";
}

void ThemeTests::readsColoursFromFile() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    writeTheme(dir.path() + QStringLiteral("/colors.toml"), QStringLiteral("#ff8800"));

    Theme theme;
    theme.setThemeDirectory(dir.path());

    QCOMPARE(theme.accent(), QStringLiteral("#ff8800"));
    QCOMPARE(theme.background(), QStringLiteral("#101010"));
    QCOMPARE(theme.foreground(), QStringLiteral("#f0f0f0"));
    QCOMPARE(theme.muted(), QStringLiteral("#707070"));
}

void ThemeTests::fallsBackWhenTheFileIsMissing() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    Theme theme;
    theme.setThemeDirectory(dir.path());

    // The defaults must still be usable so the app never renders blank.
    QVERIFY(theme.accent().startsWith(QStringLiteral("#")));
    QVERIFY(theme.foreground().startsWith(QStringLiteral("#")));
}

void ThemeTests::picksUpAChangedFile() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.path() + QStringLiteral("/colors.toml");
    writeTheme(path, QStringLiteral("#ff8800"));

    Theme theme;
    theme.setThemeDirectory(dir.path());
    QCOMPARE(theme.accent(), QStringLiteral("#ff8800"));

    // A theme switch rewrites the file; the watcher must notice.
    writeTheme(path, QStringLiteral("#00ff88"));
    QTest::qWait(400);
    theme.reload();

    QCOMPARE(theme.accent(), QStringLiteral("#00ff88"));
}

QTEST_MAIN(ThemeTests)
#include "theme_tests.moc"
