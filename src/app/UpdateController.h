#pragma once
#include <QObject>
#include <QString>
#include <QUrl>
#include <QDesktopServices>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QCryptographicHash>
#include <QProcess>
#include <QStandardPaths>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

class UpdateController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QString availableVersion READ availableVersion NOTIFY changed)
    Q_PROPERTY(QString releasesUrl READ releasesUrl CONSTANT)
public:
    explicit UpdateController(QObject* parent = nullptr) : QObject(parent) {}

    QString version() const { return QCoreApplication::applicationVersion(); }
    QString status() const { return status_; }
    bool available() const { return available_; }
    QString availableVersion() const { return availableVersion_; }
    QString releasesUrl() const { return QStringLiteral("https://github.com/OWNER/Nashella/releases/latest"); }

    Q_INVOKABLE void check() {
        available_ = false;
        availableVersion_.clear();

        const auto appDir = QDir(QCoreApplication::applicationDirPath());
        const QStringList candidates = {
            appDir.filePath("update/manifest.json"),
            QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath("update/manifest.json")
        };

        for (const auto& path : candidates) {
            QFileInfo info(path);
            if (!info.exists() || !info.isFile()) continue;
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly)) continue;
            const auto doc = QJsonDocument::fromJson(file.readAll());
            const auto obj = doc.object();
            const auto ver = obj.value("version").toString().trimmed();
            if (ver.isEmpty()) continue;

            const auto validation = validatePreparedUpdate(info.dir(), obj);
            if (ver != version()) {
                available_ = true;
                availableVersion_ = ver;
                status_ = QStringLiteral("Доступно обновление %1. %2").arg(ver, validation);
            } else {
                available_ = false;
                status_ = QStringLiteral("Установлена актуальная версия (%1). %2").arg(version(), validation);
            }
            emit changed();
            return;
        }

        status_ = QStringLiteral("Локальный пакет обновления не найден. Установлена версия %1.").arg(version());
        emit changed();
    }

    Q_INVOKABLE void openReleases() {
        QDesktopServices::openUrl(QUrl(releasesUrl()));
        status_ = QStringLiteral("Открыта страница релизов. Перед установкой проверьте SHA-256 и подпись файла.");
        emit changed();
    }

    Q_INVOKABLE void openUpdateFolder() {
        const auto appDir = QDir(QCoreApplication::applicationDirPath()).filePath("update");
        QDesktopServices::openUrl(QUrl::fromLocalFile(appDir));
    }

signals:
    void changed();

private:
    static QString validatePreparedUpdate(const QDir& manifestDir, const QJsonObject& manifest) {
        const auto files = manifest.value("files").toArray();
        if (files.isEmpty())
            return QStringLiteral("Манифест найден, но список файлов пуст — установка запрещена.");

        const QDir runtimeDir(manifestDir.filePath("runtime"));
        int checked = 0;
        for (const auto& item : files) {
            const auto obj = item.toObject();
            const auto rel = obj.value("path").toString();
            const auto expected = obj.value("sha256").toString().trimmed().toLower();
            if (rel.isEmpty() || expected.size() != 64)
                return QStringLiteral("Манифест повреждён (путь/SHA-256). Установка запрещена.");

            const QFileInfo fi(runtimeDir.filePath(rel));
            const auto canonicalRoot = QFileInfo(runtimeDir.absolutePath()).canonicalFilePath();
            const auto canonicalFile = fi.canonicalFilePath();
            if (canonicalRoot.isEmpty() || canonicalFile.isEmpty() || !canonicalFile.startsWith(canonicalRoot + QDir::separator()))
                return QStringLiteral("Недопустимый путь в манифесте. Установка запрещена.");

            QFile f(fi.absoluteFilePath());
            if (!f.open(QIODevice::ReadOnly))
                return QStringLiteral("Не удалось прочитать файл обновления: %1").arg(rel);

            const auto actual = QString::fromLatin1(QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256).toHex());
            if (actual != expected)
                return QStringLiteral("SHA-256 не совпал для %1. Установка запрещена.").arg(rel);
            ++checked;
        }

        const QString signature = verifySignatures(runtimeDir);
        return QStringLiteral("SHA-256 проверен (%1 файлов). %2").arg(QString::number(checked), signature);
    }

    static QString verifySignatures(const QDir& runtimeDir) {
        // Manual/prepared updates may be unsigned local builds; report clearly.
        // For signed packages, Authenticode must be Valid.
        const QString script =
            "$files = Get-ChildItem -LiteralPath $args[0] -Recurse -File -Include *.exe,*.dll;"
            "if(-not $files){ 'NOFILES'; exit 0 };"
            "$bad = @(); $signed = 0; $unsigned = 0;"
            "foreach($f in $files){ $s = Get-AuthenticodeSignature -LiteralPath $f.FullName;"
            " if($s.Status -eq 'Valid'){ $signed++ }"
            " elseif($s.Status -eq 'NotSigned'){ $unsigned++ }"
            " else { $bad += ($f.Name + ':' + $s.Status) } };"
            "if($bad.Count -gt 0){ 'BAD:' + ($bad -join ','); exit 0 };"
            "if($unsigned -gt 0 -and $signed -eq 0){ 'UNSIGNED:' + $unsigned; exit 0 };"
            "if($unsigned -gt 0){ 'MIXED:' + $signed + ':' + $unsigned; exit 0 };"
            "'OK:' + $signed";

        QProcess p;
        p.start(QStringLiteral("powershell.exe"),
                {QStringLiteral("-NoProfile"), QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
                 QStringLiteral("-Command"), script, QDir::toNativeSeparators(runtimeDir.absolutePath())});
        if (!p.waitForFinished(15000))
            return QStringLiteral("Проверка подписи не завершена (таймаут). Проверьте подпись вручную перед установкой.");

        const QString out = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
        if (out.startsWith("OK:"))
            return QStringLiteral("Подпись Authenticode проверена (%1 файлов).").arg(out.mid(3));
        if (out.startsWith("UNSIGNED:"))
            return QStringLiteral("Подпись: файлы не подписаны (локальная/неподписанная сборка). Перед установкой убедитесь в источнике.");
        if (out.startsWith("MIXED:"))
            return QStringLiteral("Подпись проверена частично (подписано/не подписано: %1). Проверьте источник.").arg(out.mid(6));
        if (out.startsWith("BAD:"))
            return QStringLiteral("Подпись недействительна (%1). Установка запрещена.").arg(out.mid(4));
        if (out == "NOFILES")
            return QStringLiteral("Подпись: проверять нечего (нет exe/dll).");
        return QStringLiteral("Не удалось проверить подпись. Перед установкой проверьте SHA-256 и подпись вручную.");
    }

    QString status_ = QStringLiteral("Автоматическая загрузка обновлений отключена. Проверка выполняется вручную.");
    bool available_ = false;
    QString availableVersion_;
};
