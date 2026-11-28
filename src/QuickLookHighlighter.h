#pragma once

#include <QRegularExpression>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>
#include <QVector>

class QuickLookHighlighter final : public QSyntaxHighlighter {
    Q_OBJECT
public:
    enum class Language {
        Plain,
        CStyle,
        Python,
        Shell,
        Json,
        Markdown,
        Config
    };

    explicit QuickLookHighlighter(QTextDocument *parent = nullptr);

    static Language languageForPath(const QString &path);
    void configure(Language language, bool darkPalette);
    Language language() const { return m_language; }
    bool isDarkPalette() const { return m_darkPalette; }

protected:
    void highlightBlock(const QString &text) override;

private:
    struct Rule {
        QRegularExpression pattern;
        QTextCharFormat format;
    };

    void rebuildRules();

    Language m_language = Language::Plain;
    bool m_darkPalette = true;
    QVector<Rule> m_rules;
    QTextCharFormat m_multiLineCommentFormat;
    QRegularExpression m_commentStart;
    QRegularExpression m_commentEnd;
    bool m_hasMultiLineComments = false;
};
