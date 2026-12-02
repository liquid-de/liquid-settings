#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QStringList>

// Installs the updates arch-update found, without a terminal, the same way arch-update's own
// update step does: repo packages (pacman -Syu), then AUR (paru/yay -Sua), then Flatpak.
// Root steps go through pkexec, so polkit asks for the password; the app never sees it.
// Every output line is parsed into per-package states so the page can show progress.
class UpdateRunner : public QObject
{
    Q_OBJECT
public:
    enum class Source { Repo, Aur, Flatpak };
    Q_ENUM(Source)
    enum class State { Pending, Waiting, Downloading, Downloaded, Building, Installing, Done, Failed };
    Q_ENUM(State)

    explicit UpdateRunner(QObject *parent = nullptr);

    // Packages per source, by name (first word of arch-update's state file lines).
    void start(const QHash<Source, QStringList> &packages);
    bool isRunning() const { return m_running; }
    State state(const QString &name) const { return m_states.value(name, State::Pending); }

    // The AUR helper arch-update would use: paru, then yay, or empty.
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
    // ok: every stage succeeded. cancelled: the password prompt was dismissed.
    void finished(bool ok, bool cancelled, const QString &error);

private:
    void set(const QString &name, State s);
    void nextStage();
    QString packageFromFile(const QString &file) const;

    QList<QPair<Source, QStringList>> m_queue;
    Source m_source = Source::Repo;
    QStringList m_stagePackages;
    QHash<QString, State> m_states;
    QString m_installing; // pacman's current "upgrading x..."
    QString m_lastError;
    bool m_running = false;
    bool m_allOk = true;
    bool m_cancelled = false;
    QPointer<QProcess> m_process;
    QByteArray m_buffer;
};
