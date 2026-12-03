#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QStringList>

// Installs the updates arch-update found, without a terminal, the same way arch-update's own
// update step does: repo packages (pacman -Syu), then AUR (yay -Sua), then Flatpak.
// Root steps go through pkexec, so polkit asks for the password; the app never sees it.
// Every output line is parsed into per-package states so the page can show progress.
class UpdateRunner : public QObject
{
    Q_OBJECT
public:
    enum class Source { Repo, Aur, Flatpak };
    Q_ENUM(Source)
    // NotInstalled: the transaction was refused before anything changed (another package's fault).
    enum class State { Pending, Waiting, Downloading, Downloaded, Building, Installing, Done, Failed, NotInstalled };
    Q_ENUM(State)

    explicit UpdateRunner(QObject *parent = nullptr);

    // Packages per source, by name (first word of arch-update's state file lines).
    void start(const QHash<Source, QStringList> &packages);
    bool isRunning() const { return m_running; }
    State state(const QString &name) const { return m_states.value(name, State::Pending); }
    // Why pacman refused this package ("Would break filezilla, which needs …"), if it said.
    QString problem(const QString &name) const { return m_problems.value(name); }

    // The AUR helper: yay if it's installed, or empty.
    static QString aurHelper();
    // The program and arguments for one stage (public for the tests).
    static QStringList command(Source source, const QString &aurHelper);

    // Parsing, separate from the process so the tests can feed recorded output.
    void beginStage(Source source, const QStringList &packages);
    void feed(const QString &line);
    void endStage(int exitCode);

Q_SIGNALS:
    void stateChanged(const QString &name, UpdateRunner::State state);
    void stageStarted(UpdateRunner::Source source);
    // A stage that succeeded; the page clears arch-update's state file for it.
    void stageFinished(UpdateRunner::Source source, bool ok);
    void message(const QString &text); // "Finishing up…", the last error
    void problemFound(const QString &name, const QString &text);
    // ok: every stage succeeded. cancelled: the password prompt was dismissed.
    void finished(bool ok, bool cancelled, const QString &error);

private:
    void set(const QString &name, State s);
    void addProblem(const QString &name, const QString &text);
    void nextStage();
    QString packageFromFile(const QString &file) const;

    QList<QPair<Source, QStringList>> m_queue;
    Source m_source = Source::Repo;
    QStringList m_stagePackages;
    QHash<QString, State> m_states;
    QString m_installing; // pacman's current "upgrading x..."
    QString m_lastError;
    QString m_explanation; // a readable version of pacman's detail lines, for the status line
    QHash<QString, QString> m_problems;
    QString m_lastErrorLine; // "failed to commit transaction (conflicting files)" etc.
    bool m_running = false;
    bool m_allOk = true;
    bool m_cancelled = false;
    QPointer<QProcess> m_process;
    QByteArray m_buffer;
};
