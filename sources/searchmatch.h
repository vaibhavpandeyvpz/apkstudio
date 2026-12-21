#pragma once

#include <QMetaType>
#include <QString>

struct SearchMatch {
    QString filePath;
    int lineNumber;
    QString lineText;
    int matchStart;
    int matchLength;

    bool operator==(const SearchMatch &other) const {
        return filePath == other.filePath && lineNumber == other.lineNumber;
    }
};

Q_DECLARE_METATYPE(SearchMatch)
