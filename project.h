#pragma once
#include "color.h"
#include <QString>
#include <QSize>

struct Scene {
    View view{};
    PaletteState palette;
    QSize pixels;
    bool operator==(const Scene&) const = default;
};
struct Bookmark {
    QString name;
    Scene scene;
    bool operator==(const Bookmark&) const = default;
};
struct Project {
    Scene current;
    View other{}; // last view in the opposite mode
    std::vector<Bookmark> bookmarks;
    bool operator==(const Project&) const = default;
};

// Empty result on success. On failure keep the original object / file intact.
QString saveProject(const QString& path,const Project& project);
QString loadProject(const QString& path,Project& project);
