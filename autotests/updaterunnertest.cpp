#include "pages/general/updaterunner.h"

#include <QDir>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using State = UpdateRunner::State;
using Source = UpdateRunner::Source;

class UpdateRunnerTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void pacmanOutput()
    {
        UpdateRunner r;
        const QStringList pkgs{QStringLiteral("lib32-expat"), QStringLiteral("cachyos-settings"), QStringLiteral("archlinux-contrib")};
        r.beginStage(Source::Repo, pkgs);
        const char *lines[] = {
            ":: Synchronizing package databases...",
            " core downloading...",
            ":: Starting full system upgrade...",
            "Packages (3) archlinux-contrib-20261025-2  cachyos-settings-1:1.4.6-1  lib32-expat-2.11.0-1",
            ":: Retrieving packages...",
            " lib32-expat-2.11.0-1-x86_64 downloading...",
            " cachyos-settings-1:1.4.6-1-x86_64_v3 downloading...",
        };
        for (const char *l : lines) {
            r.feed(QString::fromUtf8(l));
        }
        QCOMPARE(r.state(QStringLiteral("lib32-expat")), State::Downloading);
        QCOMPARE(r.state(QStringLiteral("cachyos-settings")), State::Downloading);
        QCOMPARE(r.state(QStringLiteral("archlinux-contrib")), State::Waiting);

        r.feed(QStringLiteral("checking package integrity..."));
        QCOMPARE(r.state(QStringLiteral("lib32-expat")), State::Downloaded);
        r.feed(QStringLiteral("upgrading archlinux-contrib..."));
        QCOMPARE(r.state(QStringLiteral("archlinux-contrib")), State::Installing);
        r.feed(QStringLiteral("installing some-new-dependency..."));
        QCOMPARE(r.state(QStringLiteral("archlinux-contrib")), State::Done);
        r.feed(QStringLiteral("( 2/3) upgrading lib32-expat"));
        QCOMPARE(r.state(QStringLiteral("lib32-expat")), State::Installing);
        r.feed(QStringLiteral(":: Running post-transaction hooks..."));
        QCOMPARE(r.state(QStringLiteral("lib32-expat")), State::Done);

        QSignalSpy finished(&r, &UpdateRunner::stageFinished);
        r.endStage(0);
        QCOMPARE(r.state(QStringLiteral("cachyos-settings")), State::Done);
        QCOMPARE(finished.size(), 1);
        QCOMPARE(finished.first().at(1).toBool(), true);
    }

    void failure()
    {
        UpdateRunner r;
        r.beginStage(Source::Repo, {QStringLiteral("a"), QStringLiteral("b")});
        r.feed(QStringLiteral("upgrading a..."));
        r.feed(QStringLiteral("error: failed to commit transaction (conflicting files)"));
        QSignalSpy finished(&r, &UpdateRunner::stageFinished);
        r.endStage(1);
        QCOMPARE(r.state(QStringLiteral("a")), State::Failed);
        QCOMPARE(r.state(QStringLiteral("b")), State::Failed);
        QCOMPARE(finished.first().at(1).toBool(), false);
    }

    // A mirror that has the new library but not yet the rebuilt program using it.
    void brokenDependency()
    {
        UpdateRunner r;
        const QStringList pkgs{QStringLiteral("libfilezilla"), QStringLiteral("expat"), QStringLiteral("guile")};
        r.beginStage(Source::Repo, pkgs);
        QSignalSpy problems(&r, &UpdateRunner::problemFound);
        for (const char *l : {":: Synchronizing package databases...", ":: Starting full system upgrade...", "resolving dependencies...",
                              "looking for conflicting packages...",
                              "error: failed to prepare transaction (could not satisfy dependencies)",
                              ":: installing libfilezilla (1:0.60.0-1) breaks dependency 'libfilezilla.so=61-64' required by filezilla"}) {
            r.feed(QString::fromUtf8(l));
        }
        QSignalSpy finished(&r, &UpdateRunner::finished);
        r.endStage(1);
        QCOMPARE(problems.size(), 1);
        QCOMPARE(problems.first().at(0).toString(), QStringLiteral("libfilezilla"));
        QVERIFY(r.problem(QStringLiteral("libfilezilla")).contains(QStringLiteral("filezilla")));
        QCOMPARE(r.state(QStringLiteral("libfilezilla")), State::Failed);
        QCOMPARE(r.state(QStringLiteral("expat")), State::NotInstalled);
        QCOMPARE(r.state(QStringLiteral("guile")), State::NotInstalled);
    }

    void fileConflict()
    {
        UpdateRunner r;
        r.beginStage(Source::Repo, {QStringLiteral("a"), QStringLiteral("b")});
        r.feed(QStringLiteral("error: failed to commit transaction (conflicting files)"));
        r.feed(QStringLiteral("a: /usr/bin/a-tool exists in filesystem"));
        r.endStage(1);
        QCOMPARE(r.state(QStringLiteral("a")), State::Failed);
        QCOMPARE(r.state(QStringLiteral("b")), State::NotInstalled);
        QVERIFY(r.problem(QStringLiteral("a")).contains(QStringLiteral("/usr/bin/a-tool")));
    }

    void passwordDismissed()
    {
        UpdateRunner r;
        r.beginStage(Source::Repo, {QStringLiteral("a")});
        r.endStage(126);
        QCOMPARE(r.state(QStringLiteral("a")), State::Pending);
    }

    void aurBuild()
    {
        UpdateRunner r;
        r.beginStage(Source::Aur, {QStringLiteral("pdfcraft-bin")});
        r.feed(QStringLiteral("==> Making package: pdfcraft-bin 0.23.2-1 (Wed Dec  2 22:30:00 2026)"));
        QCOMPARE(r.state(QStringLiteral("pdfcraft-bin")), State::Building);
        r.feed(QStringLiteral("upgrading pdfcraft-bin..."));
        QCOMPARE(r.state(QStringLiteral("pdfcraft-bin")), State::Installing);
        r.endStage(0);
        QCOMPARE(r.state(QStringLiteral("pdfcraft-bin")), State::Done);
    }

    // No clone to re-clone: skip the package, retry the others.
    void aurFetchError()
    {
        QTemporaryDir cache;
        UpdateRunner r;
        r.setAurBuildDir(cache.path());
        r.beginStage(Source::Aur, {QStringLiteral("a"), QStringLiteral("idea"), QStringLiteral("c")});
        r.feed(QStringLiteral(":: Checking for conflicts..."));
        r.feed(QStringLiteral("-> error fetching idea: fatal: not a git repository (or any of the parent directories): .git"));
        QSignalSpy finished(&r, &UpdateRunner::stageFinished);
        r.endStage(1);
        QCOMPARE(finished.first().at(1).toBool(), false);
        QCOMPARE(r.state(QStringLiteral("idea")), State::Failed);
        QVERIFY(r.problem(QStringLiteral("idea")).contains(QStringLiteral("not a git repository")));
        // The others wait for the retry.
        QCOMPARE(r.state(QStringLiteral("a")), State::Waiting);
        QCOMPARE(r.state(QStringLiteral("c")), State::Waiting);
    }

    // A clone git can't pull: delete it, retry with it, and skip it only if it fails again.
    void aurReclone()
    {
        QTemporaryDir cache;
        QVERIFY(QDir(cache.path()).mkpath(QStringLiteral("idea/.git")));
        UpdateRunner r;
        r.setAurBuildDir(cache.path());
        const QStringList pkgs{QStringLiteral("a"), QStringLiteral("idea")};
        r.beginStage(Source::Aur, pkgs);
        r.feed(QStringLiteral("-> error fetching idea: error: could not apply 1a2b3c... upgpkg: 2026.3.2-1"));
        r.endStage(1);
        QVERIFY(!QDir(cache.path() + QStringLiteral("/idea")).exists());
        QCOMPARE(r.state(QStringLiteral("idea")), State::Waiting);
        QVERIFY(r.problem(QStringLiteral("idea")).isEmpty());

        // The retry clones it fresh and fails again: now it's skipped.
        QVERIFY(QDir(cache.path()).mkpath(QStringLiteral("idea/.git")));
        r.beginStage(Source::Aur, pkgs);
        r.feed(QStringLiteral("-> error fetching idea: fatal: could not read from remote repository"));
        r.endStage(1);
        QVERIFY(QDir(cache.path() + QStringLiteral("/idea")).exists());
        QCOMPARE(r.state(QStringLiteral("idea")), State::Failed);
        QCOMPARE(r.state(QStringLiteral("a")), State::Waiting);
    }

    // Offline: keep the cached clone, skip the package.
    void aurFetchNetworkError()
    {
        QTemporaryDir cache;
        QVERIFY(QDir(cache.path()).mkpath(QStringLiteral("idea/.git")));
        UpdateRunner r;
        r.setAurBuildDir(cache.path());
        r.beginStage(Source::Aur, {QStringLiteral("a"), QStringLiteral("idea")});
        r.feed(QStringLiteral("-> error fetching idea: fatal: unable to access 'https://aur.archlinux.org/idea.git/': Could not resolve host: aur.archlinux.org"));
        r.endStage(1);
        QVERIFY(QDir(cache.path() + QStringLiteral("/idea/.git")).exists());
        QCOMPARE(r.state(QStringLiteral("idea")), State::Failed);
        QCOMPARE(r.state(QStringLiteral("a")), State::Waiting);
    }

    // Every package failed on the network: nothing left to retry, the stage fails.
    void aurFetchAllFailed()
    {
        QTemporaryDir cache;
        UpdateRunner r;
        r.setAurBuildDir(cache.path());
        r.beginStage(Source::Aur, {QStringLiteral("a")});
        r.feed(QStringLiteral("-> error fetching a: fatal: unable to access 'https://aur.archlinux.org/a.git/': Connection timed out"));
        r.endStage(1);
        QCOMPARE(r.state(QStringLiteral("a")), State::Failed);
        QVERIFY(!r.problem(QStringLiteral("a")).isEmpty());
    }

    void repairAurCache()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.path();
        QVERIFY(QDir(root).mkpath(QStringLiteral("broken/.git/objects")));
        QVERIFY(QDir(root).mkpath(QStringLiteral("fresh")));
        QVERIFY(QDir(root).mkpath(QStringLiteral("good")));
        QProcess git;
        git.start(QStringLiteral("git"), {QStringLiteral("init"), QStringLiteral("-q"), root + QStringLiteral("/good")});
        QVERIFY(git.waitForFinished());
        QCOMPARE(git.exitCode(), 0);

        const QStringList removed =
            UpdateRunner::repairAurCache(root, {QStringLiteral("broken"), QStringLiteral("fresh"), QStringLiteral("good"), QStringLiteral("missing"), QStringLiteral("../x")});
        QCOMPARE(removed, QStringList{QStringLiteral("broken")});
        QVERIFY(!QDir(root + QStringLiteral("/broken")).exists());
        QVERIFY(QDir(root + QStringLiteral("/fresh")).exists());
        QVERIFY(QDir(root + QStringLiteral("/good/.git")).exists());
    }

    void commands()
    {
        QCOMPARE(UpdateRunner::command(Source::Repo, {}).mid(0, 3), (QStringList{QStringLiteral("pkexec"), QStringLiteral("pacman"), QStringLiteral("-Syu")}));
        const QStringList yay = UpdateRunner::command(Source::Aur, QStringLiteral("yay"));
        QVERIFY(yay.contains(QStringLiteral("--sudo")));
        QVERIFY(!yay.contains(QStringLiteral("sudo")));
        QCOMPARE(yay.at(1), QStringLiteral("-Sua"));
        const QStringList retry = UpdateRunner::command(Source::Aur, QStringLiteral("yay"), {QStringLiteral("a"), QStringLiteral("c")});
        QCOMPARE(retry.mid(1, 3), (QStringList{QStringLiteral("-S"), QStringLiteral("--aur"), QStringLiteral("--needed")}));
        QCOMPARE(retry.mid(retry.size() - 2), (QStringList{QStringLiteral("a"), QStringLiteral("c")}));
    }
};

QTEST_GUILESS_MAIN(UpdateRunnerTest)
#include "updaterunnertest.moc"
