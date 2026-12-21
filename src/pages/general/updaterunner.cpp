#include "updaterunner.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>

#include <KLocalizedString>

UpdateRunner::UpdateRunner(QObject *parent)
    : QObject(parent)
{
}

QString UpdateRunner::aurHelper()
{
    const QString yay = QStringLiteral("yay");
    return QStandardPaths::findExecutable(yay).isEmpty() ? QString() : yay;
}

QString UpdateRunner::aurBuildDir()
{
    QFile config(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/yay/config.json"));
    if (config.open(QIODevice::ReadOnly)) {
        const QString dir = QJsonDocument::fromJson(config.readAll()).object().value(QStringLiteral("buildDir")).toString();
        if (!dir.isEmpty()) {
            return dir;
        }
    }
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/yay");
}

bool UpdateRunner::removeAurClone(const QString &buildDir, const QString &package)
{
    if (buildDir.isEmpty() || package.isEmpty() || package.contains(QLatin1Char('/')) || package.startsWith(QLatin1Char('.'))) {
        return false;
    }
    QDir dir(buildDir + QLatin1Char('/') + package);
    return dir.exists() && dir.removeRecursively();
}

QStringList UpdateRunner::repairAurCache(const QString &buildDir, const QStringList &packages)
{
    QStringList removed;
    if (buildDir.isEmpty()) {
        return removed;
    }
    for (const QString &p : packages) {
        if (p.isEmpty() || p.contains(QLatin1Char('/')) || p.startsWith(QLatin1Char('.'))) {
            continue;
        }
        const QString dir = buildDir + QLatin1Char('/') + p;
        if (!QFileInfo(dir + QStringLiteral("/.git")).isDir()) {
            continue; // no clone yet: yay clones it
        }
        QProcess git;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.remove(QStringLiteral("GIT_DIR"));
        env.insert(QStringLiteral("GIT_CEILING_DIRECTORIES"), buildDir); // don't find a repo above the clone
        git.setProcessEnvironment(env);
        git.start(QStringLiteral("git"), {QStringLiteral("-C"), dir, QStringLiteral("rev-parse"), QStringLiteral("--git-dir")});
        if (!git.waitForFinished(5000) || git.exitStatus() != QProcess::NormalExit) {
            continue; // no git, or it hung: leave the clone alone
        }
        if (git.exitCode() != 0 && removeAurClone(buildDir, p)) {
            removed.append(p);
        }
    }
    return removed;
}

QStringList UpdateRunner::command(Source source, const QString &aurHelper, const QStringList &targets)
{
    switch (source) {
    case Source::Repo:
        // No progress bars and no colour: one plain line per event ("upgrading foo...").
        return {QStringLiteral("pkexec"), QStringLiteral("pacman"), QStringLiteral("-Syu"), QStringLiteral("--noconfirm"),
                QStringLiteral("--noprogressbar"), QStringLiteral("--color"), QStringLiteral("never")};
    case Source::Aur: {
        // The helper builds as you and asks pkexec (polkit) instead of sudo to install,
        // since sudo would need a terminal for the password.
        const QStringList operation = targets.isEmpty() ? QStringList{QStringLiteral("-Sua")}
                                                        : QStringList{QStringLiteral("-S"), QStringLiteral("--aur"), QStringLiteral("--needed")};
        return QStringList{aurHelper} + operation + QStringList{QStringLiteral("--noconfirm"), QStringLiteral("--color"), QStringLiteral("never"),
                QStringLiteral("--sudo"), QStringLiteral("pkexec"), QStringLiteral("--answerclean"), QStringLiteral("None"),
                QStringLiteral("--answerdiff"), QStringLiteral("None"), QStringLiteral("--answeredit"), QStringLiteral("None")}
            + targets;
    }
    case Source::Flatpak:
        return {QStringLiteral("flatpak"), QStringLiteral("update"), QStringLiteral("-y"), QStringLiteral("--noninteractive")};
    }
    return {};
}

void UpdateRunner::start(const QHash<Source, QStringList> &packages)
{
    if (m_running) {
        return;
    }
    m_queue.clear();
    m_states.clear();
    m_problems.clear();
    m_explanation.clear();
    m_allOk = true;
    m_cancelled = false;
    m_lastError.clear();
    m_aurTargets.clear();
    m_recloned.clear();
    for (Source s : {Source::Repo, Source::Aur, Source::Flatpak}) {
        const QStringList list = packages.value(s);
        if (list.isEmpty() || (s == Source::Aur && aurHelper().isEmpty())) {
            continue;
        }
        m_queue.append({s, list});
        for (const QString &p : list) {
            set(p, State::Waiting);
        }
    }
    m_running = true;
    nextStage();
}

void UpdateRunner::nextStage()
{
    if (m_queue.isEmpty() || m_cancelled) {
        m_running = false;
        Q_EMIT finished(m_allOk, m_cancelled, m_lastError);
        return;
    }
    const auto [source, packages] = m_queue.takeFirst();
    beginStage(source, packages);

    if (source == Source::Aur) {
        repairAurCache(aurBuildDirectory(), packages);
    }
    const QStringList cmd = command(source, aurHelper(), source == Source::Aur ? m_aurTargets : QStringList());
    auto *p = new QProcess(this);
    m_process = p;
    m_buffer.clear();
    p->setProcessChannelMode(QProcess::MergedChannels);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C")); // the parser reads English output
    p->setProcessEnvironment(env);
    connect(p, &QProcess::readyRead, this, [this, p]() {
        m_buffer += p->readAll();
        int nl;
        while ((nl = m_buffer.indexOf('\n')) >= 0) {
            feed(QString::fromUtf8(m_buffer.left(nl)));
            m_buffer.remove(0, nl + 1);
        }
    });
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus status) {
        if (!m_buffer.isEmpty()) {
            feed(QString::fromUtf8(m_buffer));
            m_buffer.clear();
        }
        p->deleteLater();
        endStage(status == QProcess::NormalExit ? code : -1);
        nextStage();
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            m_lastError = p->errorString();
            p->deleteLater();
            endStage(-1);
            nextStage();
        }
    });
    p->start(cmd.first(), cmd.mid(1));
}

void UpdateRunner::beginStage(Source source, const QStringList &packages)
{
    m_source = source;
    m_stagePackages = packages;
    m_installing.clear();
    m_fetchErrors.clear();
    Q_EMIT stageStarted(source);
    for (const QString &p : packages) {
        set(p, State::Waiting);
    }
    if (source == Source::Flatpak) {
        // flatpak's non-interactive output isn't per package in a stable form.
        for (const QString &p : packages) {
            set(p, State::Installing);
        }
    }
}

QString UpdateRunner::packageFromFile(const QString &file) const
{
    // "foo-bar-1:2.0-1-x86_64[.pkg.tar.zst]" → "foo-bar" (name, then version-release-arch).
    QString f = file;
    const int ext = f.indexOf(QLatin1String(".pkg.tar"));
    if (ext > 0) {
        f.truncate(ext);
    }
    QString best;
    for (const QString &p : m_stagePackages) {
        if (p.size() > best.size() && f.startsWith(p + QLatin1Char('-')) && f.mid(p.size() + 1).count(QLatin1Char('-')) == 2) {
            best = p;
        }
    }
    return best;
}

void UpdateRunner::feed(const QString &raw)
{
    const QString line = raw.trimmed();
    if (line.isEmpty()) {
        return;
    }
    static const QRegularExpression install(QStringLiteral("^(?:\\(\\s*\\d+/\\d+\\)\\s*)?(upgrading|installing|reinstalling|downgrading) (\\S+?)(?:\\.\\.\\.)?$"));
    static const QRegularExpression download(QStringLiteral("^(\\S+) downloading\\.\\.\\.$"));
    static const QRegularExpression making(QStringLiteral("^==> Making package: (\\S+)"));

    if (const auto m = install.match(line); m.hasMatch()) {
        if (!m_installing.isEmpty()) {
            set(m_installing, State::Done);
        }
        const QString name = m.captured(2);
        m_installing = m_stagePackages.contains(name) ? name : QString();
        if (!m_installing.isEmpty()) {
            set(m_installing, State::Installing);
        }
        return;
    }
    if (const auto m = download.match(line); m.hasMatch()) {
        const QString name = packageFromFile(m.captured(1));
        if (!name.isEmpty() && state(name) == State::Waiting) {
            set(name, State::Downloading);
        }
        return;
    }
    if (const auto m = making.match(line); m.hasMatch()) {
        if (m_stagePackages.contains(m.captured(1))) {
            set(m.captured(1), State::Building);
        }
        return;
    }
    if (line.startsWith(QLatin1String(":: Running post-transaction hooks"))) {
        if (!m_installing.isEmpty()) {
            set(m_installing, State::Done);
            m_installing.clear();
        }
        Q_EMIT message(i18n("Finishing up…"));
        return;
    }
    if (line.startsWith(QLatin1String("checking package integrity")) || line.startsWith(QLatin1String(":: Processing package changes"))) {
        // Everything is downloaded once pacman verifies packages.
        for (const QString &p : std::as_const(m_stagePackages)) {
            if (state(p) == State::Downloading) {
                set(p, State::Downloaded);
            }
        }
        return;
    }
    // pacman's details after "error: failed to prepare/commit transaction".
    static const QRegularExpression breaks(QStringLiteral("^:: installing (\\S+) \\(([^)]*)\\) breaks dependency '([^']+)' required by (\\S+)"));
    static const QRegularExpression unsatisfied(QStringLiteral("^:: unable to satisfy dependency '([^']+)' required by (\\S+)"));
    static const QRegularExpression conflict(QStringLiteral("^:: (\\S+) and (\\S+) are in conflict"));
    static const QRegularExpression exists(QStringLiteral("^(\\S+): (/\\S*) exists in filesystem"));
    if (const auto m = breaks.match(line); m.hasMatch()) {
        const QString pkg = m.captured(1);
        const QString user = m.captured(4);
        addProblem(pkg, i18n("Would break %1, which still needs the older version", user));
        if (m_explanation.isEmpty()) {
            m_explanation = i18n("%1 %2 would break %3, which still needs the older version, so nothing was installed. "
                                 "This usually clears up once the repository publishes the matching %3 update; check again later.",
                                 pkg, m.captured(2), user);
        }
        return;
    }
    if (const auto m = unsatisfied.match(line); m.hasMatch()) {
        addProblem(m.captured(2), i18n("Needs %1, which isn't available", m.captured(1)));
        if (m_explanation.isEmpty()) {
            m_explanation = i18n("%1 needs %2, which isn't available yet, so nothing was installed. Check again later.", m.captured(2), m.captured(1));
        }
        return;
    }
    if (const auto m = conflict.match(line); m.hasMatch()) {
        addProblem(m.captured(1), i18n("Conflicts with %1", m.captured(2)));
        addProblem(m.captured(2), i18n("Conflicts with %1", m.captured(1)));
        if (m_explanation.isEmpty()) {
            m_explanation = i18n("%1 and %2 conflict and one has to be removed. Use Update in Terminal to choose.", m.captured(1), m.captured(2));
        }
        return;
    }
    if (const auto m = exists.match(line); m.hasMatch()) {
        addProblem(m.captured(1), i18n("%1 already exists", m.captured(2)));
        if (m_explanation.isEmpty()) {
            m_explanation = i18n("%1 would overwrite %2, which another program put there, so nothing was installed.", m.captured(1), m.captured(2));
        }
        return;
    }
    // yay couldn't clone or pull a package's build files; it stops before building anything.
    static const QRegularExpression fetch(QStringLiteral("^(?:-> )?error fetching (\\S+): (.*)$"));
    if (const auto m = fetch.match(line); m.hasMatch()) {
        const QString pkg = m.captured(1);
        m_fetchErrors.insert(pkg, m.captured(2));
        m_lastError = i18n("Couldn't download the build files for %1: %2", pkg, m.captured(2));
        Q_EMIT message(m_lastError);
        return;
    }
    if (line.startsWith(QLatin1String("error:")) || line.startsWith(QLatin1String("==> ERROR:")) || line.startsWith(QLatin1String("-> "))) {
        m_lastError = line.section(QLatin1Char(':'), 1).trimmed();
        if (line.startsWith(QLatin1String("-> "))) {
            m_lastError = line.mid(3);
        }
        Q_EMIT message(m_lastError);
    }
}

void UpdateRunner::endStage(int exitCode)
{
    // pkexec: 126 = the password prompt was dismissed, 127 = not authorized.
    if (m_source != Source::Flatpak && (exitCode == 126 || exitCode == 127) && m_installing.isEmpty()) {
        bool anyStarted = false;
        for (const QString &p : std::as_const(m_stagePackages)) {
            anyStarted |= state(p) != State::Waiting;
        }
        if (!anyStarted) {
            m_cancelled = true;
            m_allOk = false;
            for (const QString &p : std::as_const(m_stagePackages)) {
                set(p, State::Pending);
            }
            // The queued stages never ran either.
            for (const auto &stage : std::as_const(m_queue)) {
                for (const QString &p : stage.second) {
                    set(p, State::Pending);
                }
            }
            m_queue.clear();
            Q_EMIT stageFinished(m_source, false);
            return;
        }
    }
    if (m_source == Source::Aur && exitCode != 0 && !m_fetchErrors.isEmpty()) {
        // yay stops everything when one package's files can't be fetched. A clone git can't
        // pull (history rewritten on the AUR, a failed rebase) is deleted and cloned fresh;
        // a package that still fails, or failed on the network, is skipped. Each package is
        // re-cloned and skipped at most once, so the retries end.
        static const QRegularExpression network(QStringLiteral(
            "unable to access|Could not resolve|Failed to connect|Connection (?:timed out|refused|reset)|timed out|"
            "remote end hung up|early EOF|Temporary failure|Network is unreachable|SSL"), QRegularExpression::CaseInsensitiveOption);
        bool anyStarted = false;
        for (const QString &p : std::as_const(m_stagePackages)) {
            anyStarted |= state(p) == State::Building || state(p) == State::Installing || state(p) == State::Done;
        }
        if (!anyStarted) {
            const QString buildDir = aurBuildDirectory();
            QStringList skipped;
            bool recloned = false;
            for (auto it = m_fetchErrors.cbegin(); it != m_fetchErrors.cend(); ++it) {
                if (!m_recloned.contains(it.key()) && !network.match(it.value()).hasMatch() && removeAurClone(buildDir, it.key())) {
                    m_recloned.append(it.key());
                    recloned = true;
                } else {
                    skipped.append(it.key());
                }
            }
            QStringList rest;
            for (const QString &p : std::as_const(m_stagePackages)) {
                if (!skipped.contains(p)) {
                    rest.append(p);
                }
            }
            if (!rest.isEmpty() && (recloned || rest.size() < m_stagePackages.size())) {
                for (const QString &p : std::as_const(m_stagePackages)) {
                    if (rest.contains(p)) {
                        set(p, State::Waiting);
                    } else {
                        addProblem(p, i18n("Couldn't download its build files: %1", m_fetchErrors.value(p)));
                        set(p, State::Failed);
                        m_allOk = false;
                    }
                }
                m_aurTargets = rest;
                m_queue.prepend({Source::Aur, rest});
                m_installing.clear();
                Q_EMIT stageFinished(m_source, false);
                return;
            }
        }
        for (auto it = m_fetchErrors.cbegin(); it != m_fetchErrors.cend(); ++it) {
            addProblem(it.key(), i18n("Couldn't download its build files: %1", it.value()));
        }
    }
    const bool ok = exitCode == 0;
    // Refused before installing anything: only the packages pacman named are at fault.
    bool anyInstalled = false;
    for (const QString &p : std::as_const(m_stagePackages)) {
        anyInstalled |= state(p) == State::Installing || state(p) == State::Done;
    }
    for (const QString &p : std::as_const(m_stagePackages)) {
        if (state(p) == State::Done) {
            continue;
        }
        if (ok) {
            set(p, State::Done);
        } else if (!anyInstalled && !m_problems.isEmpty() && !m_problems.contains(p)) {
            set(p, State::NotInstalled);
        } else {
            set(p, State::Failed);
        }
    }
    m_installing.clear();
    if (!ok) {
        m_allOk = false;
        if (!m_explanation.isEmpty()) {
            m_lastError = m_explanation;
        } else if (m_lastError.isEmpty()) {
            m_lastError = i18n("The update stopped with an error (exit code %1).", exitCode);
        }
        if (m_source == Source::Repo) {
            // Like arch-update: don't build AUR packages on top of a failed system update.
            // Flatpak doesn't depend on pacman, so it still runs.
            for (auto it = m_queue.begin(); it != m_queue.end();) {
                if (it->first != Source::Aur) {
                    ++it;
                    continue;
                }
                for (const QString &p : std::as_const(it->second)) {
                    set(p, State::Pending);
                }
                it = m_queue.erase(it);
            }
        }
    }
    Q_EMIT stageFinished(m_source, ok);
}

void UpdateRunner::addProblem(const QString &name, const QString &text)
{
    if (!m_problems.contains(name)) {
        m_problems.insert(name, text);
        Q_EMIT problemFound(name, text);
    }
}

void UpdateRunner::set(const QString &name, State s)
{
    if (m_states.value(name, State::Pending) == s && m_states.contains(name)) {
        return;
    }
    m_states.insert(name, s);
    Q_EMIT stateChanged(name, s);
}
