#ifndef SEARCHPATTERN_H
#define SEARCHPATTERN_H

#include <QRegularExpression>

inline QRegularExpression makeSearchPattern(const QString &term, bool regexp, bool wholeWords, bool caseSensitive)
{
    QString expression = regexp ? term : QRegularExpression::escape(term);
    if (wholeWords) {
        expression = "(?<!\\w)(?:" + expression + ")(?!\\w)";
    }
    auto options = QRegularExpression::UseUnicodePropertiesOption | QRegularExpression::MultilineOption;
    if (!caseSensitive) {
        options |= QRegularExpression::CaseInsensitiveOption;
    }
    return QRegularExpression(expression, options);
}

#endif // SEARCHPATTERN_H
