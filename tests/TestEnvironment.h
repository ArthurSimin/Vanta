#pragma once

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <QTemporaryDir>

// Points HOME and every XDG directory at a temporary folder, so a test can
// never read or write the library of the person running it. Create it before
// anything that resolves a path.
class TestEnvironment
{
public:
    TestEnvironment()
    {
        redirect("HOME", QStringLiteral("home"));
        redirect("XDG_CONFIG_HOME", QStringLiteral("config"));
        redirect("XDG_DATA_HOME", QStringLiteral("data"));
        redirect("XDG_CACHE_HOME", QStringLiteral("cache"));
        redirect("XDG_RUNTIME_DIR", QStringLiteral("run"));
    }

    QString path(const QString &relative) const { return QDir(m_root.path()).filePath(relative); }

    QString write(const QString &relative, const QByteArray &data = "x", bool executable = false) const
    {
        const QString target = path(relative);
        QDir().mkpath(QFileInfo(target).absolutePath());
        QFile file(target);
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size())
            return {};
        file.close();
        if (executable)
            file.setPermissions(file.permissions() | QFileDevice::ExeOwner);
        return target;
    }

    // A folder that passes for a Proton build Vanta installed.
    QString addProton(const QString &name, const QByteArray &version, const QByteArray &runtimeAppId = {}) const
    {
        const QString base = QStringLiteral("data/vanta/runners/proton/") + name;
        write(base + QStringLiteral("/version"), version);
        if (!runtimeAppId.isEmpty()) {
            write(base + QStringLiteral("/toolmanifest.vdf"),
                  "\"manifest\"\n{\n  \"require_tool_appid\" \"" + runtimeAppId + "\"\n}\n");
        }
        return write(base + QStringLiteral("/proton"), "#!/bin/sh\n", true);
    }

private:
    void redirect(const char *variable, const QString &folder)
    {
        const QString target = path(folder);
        QDir().mkpath(target);
        // Qt refuses a runtime directory that others can read.
        QFile::setPermissions(target, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        qputenv(variable, target.toLocal8Bit());
    }

    QTemporaryDir m_root;
};
