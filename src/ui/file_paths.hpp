#pragma once

#include <QFileInfo>
#include <QSettings>
#include <QString>

/// File dialog helpers shared by the main window sources.
namespace borba::draw::ui::file_paths {

/// Settings key of the folder the last file dialog ended in.
inline constexpr auto LAST_DIRECTORY_KEY = "lastDirectory";

/// The path with `extension` appended unless it already ends with it.
/// @param path the chosen path; empty stays empty
/// @param extension the extension, without the dot
inline QString with_extension(QString path, const char* extension) {
    const QString suffix = QStringLiteral(".") + QString::fromLatin1(extension);
    if (!path.isEmpty() && !path.endsWith(suffix, Qt::CaseInsensitive)) {
        path += suffix;
    }
    return path;
}

/// A file dialog filter such as "SVG drawing (*.svg)".
/// @param name what the files are
/// @param extension their extension, without the dot
inline QString filter(const QString& name, const char* extension) {
    return QStringLiteral("%1 (*.%2)").arg(name, QString::fromLatin1(extension));
}

inline QString last_directory() {
    return QSettings{}.value(QString::fromLatin1(LAST_DIRECTORY_KEY)).toString();
}

/// @param path a file just chosen; its folder is offered next time
inline void remember_directory(const QString& path) {
    QSettings{}.setValue(QString::fromLatin1(LAST_DIRECTORY_KEY), QFileInfo{path}.absolutePath());
}

} // namespace borba::draw::ui::file_paths
