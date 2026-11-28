#include "QuickLookHighlighter.h"

#include <QColor>
#include <QFileInfo>
#include <QFont>

QuickLookHighlighter::QuickLookHighlighter(QTextDocument *parent)
    : QSyntaxHighlighter(parent) {
    rebuildRules();
}

QuickLookHighlighter::Language QuickLookHighlighter::languageForPath(const QString &path) {
    const QFileInfo fi(path);
    const QString name = fi.fileName().toLower();
    const QString ext = fi.suffix().toLower();

    if (name == QLatin1String("cmakelists.txt") || ext == QLatin1String("cmake")
        || ext == QLatin1String("ini") || ext == QLatin1String("conf")
        || ext == QLatin1String("cfg") || ext == QLatin1String("toml")
        || ext == QLatin1String("yaml") || ext == QLatin1String("yml")
        || ext == QLatin1String("desktop")) {
        return Language::Config;
    }
    if (ext == QLatin1String("md") || ext == QLatin1String("markdown")) {
        return Language::Markdown;
    }
    if (ext == QLatin1String("json") || ext == QLatin1String("jsonl")) {
        return Language::Json;
    }
    if (ext == QLatin1String("py") || ext == QLatin1String("pyi")) {
        return Language::Python;
    }
    if (ext == QLatin1String("sh") || ext == QLatin1String("bash")
        || ext == QLatin1String("zsh") || name == QLatin1String("pkgbuild")) {
        return Language::Shell;
    }
    if (ext == QLatin1String("c") || ext == QLatin1String("h")
        || ext == QLatin1String("cc") || ext == QLatin1String("cpp")
        || ext == QLatin1String("cxx") || ext == QLatin1String("hpp")
        || ext == QLatin1String("hh") || ext == QLatin1String("rs")
        || ext == QLatin1String("go") || ext == QLatin1String("java")
        || ext == QLatin1String("js") || ext == QLatin1String("ts")
        || ext == QLatin1String("tsx") || ext == QLatin1String("jsx")
        || ext == QLatin1String("cs") || ext == QLatin1String("swift")
        || ext == QLatin1String("kt")) {
        return Language::CStyle;
    }
    return Language::Plain;
}

void QuickLookHighlighter::configure(Language language, bool darkPalette) {
    if (m_language == language && m_darkPalette == darkPalette) {
        return;
    }
    m_language = language;
    m_darkPalette = darkPalette;
    rebuildRules();
    rehighlight();
}

void QuickLookHighlighter::rebuildRules() {
    m_rules.clear();
    m_hasMultiLineComments = false;

    if (m_language == Language::Plain) {
        return;
    }

    auto makeFmt = [](const char *hex, bool bold = false, bool italic = false) {
        QTextCharFormat fmt;
        fmt.setForeground(QColor(QString::fromLatin1(hex)));
        if (bold) fmt.setFontWeight(QFont::Bold);
        if (italic) fmt.setFontItalic(true);
        return fmt;
    };

    const QTextCharFormat keywordFmt = m_darkPalette ? makeFmt("#c792ea", true) : makeFmt("#7c2ae8", true);
    const QTextCharFormat stringFmt  = m_darkPalette ? makeFmt("#c3e88d")       : makeFmt("#1f7a3e");
    const QTextCharFormat numberFmt  = m_darkPalette ? makeFmt("#f78c6c")       : makeFmt("#c25400");
    const QTextCharFormat commentFmt = m_darkPalette ? makeFmt("#7f8c9b", false, true) : makeFmt("#6c757d", false, true);
    const QTextCharFormat preprocFmt = m_darkPalette ? makeFmt("#82aaff")       : makeFmt("#005cc5");
    const QTextCharFormat headingFmt = m_darkPalette ? makeFmt("#82aaff", true) : makeFmt("#0b57d0", true);
    const QTextCharFormat codeFmt    = m_darkPalette ? makeFmt("#ffcb6b")       : makeFmt("#9a3412");
    const QTextCharFormat keyFmt     = m_darkPalette ? makeFmt("#89ddff")       : makeFmt("#005cc5");

    if (m_language == Language::CStyle) {
        const QStringList keywords = {
            QStringLiteral("alignas"), QStringLiteral("auto"), QStringLiteral("bool"),
            QStringLiteral("break"), QStringLiteral("case"), QStringLiteral("catch"),
            QStringLiteral("char"), QStringLiteral("class"), QStringLiteral("const"),
            QStringLiteral("constexpr"), QStringLiteral("continue"), QStringLiteral("default"),
            QStringLiteral("delete"), QStringLiteral("do"), QStringLiteral("double"),
            QStringLiteral("else"), QStringLiteral("enum"), QStringLiteral("explicit"),
            QStringLiteral("export"), QStringLiteral("extern"), QStringLiteral("false"),
            QStringLiteral("final"), QStringLiteral("float"), QStringLiteral("fn"),
            QStringLiteral("for"), QStringLiteral("func"), QStringLiteral("function"),
            QStringLiteral("if"), QStringLiteral("impl"), QStringLiteral("import"),
            QStringLiteral("in"), QStringLiteral("inline"), QStringLiteral("int"),
            QStringLiteral("interface"), QStringLiteral("let"), QStringLiteral("long"),
            QStringLiteral("match"), QStringLiteral("mut"), QStringLiteral("namespace"),
            QStringLiteral("new"), QStringLiteral("noexcept"), QStringLiteral("null"),
            QStringLiteral("nullptr"), QStringLiteral("override"), QStringLiteral("package"),
            QStringLiteral("private"), QStringLiteral("protected"), QStringLiteral("pub"),
            QStringLiteral("public"), QStringLiteral("return"), QStringLiteral("short"),
            QStringLiteral("signed"), QStringLiteral("sizeof"), QStringLiteral("static"),
            QStringLiteral("struct"), QStringLiteral("switch"), QStringLiteral("template"),
            QStringLiteral("this"), QStringLiteral("throw"), QStringLiteral("trait"),
            QStringLiteral("true"), QStringLiteral("try"), QStringLiteral("type"),
            QStringLiteral("typedef"), QStringLiteral("typename"), QStringLiteral("unsigned"),
            QStringLiteral("use"), QStringLiteral("using"), QStringLiteral("var"),
            QStringLiteral("virtual"), QStringLiteral("void"), QStringLiteral("while")
        };
        m_rules.push_back({QRegularExpression(QStringLiteral("\\b(%1)\\b").arg(keywords.join(QLatin1Char('|')))), keywordFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("^\\s*#\\w+.*$")), preprocFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("\\b0x[0-9a-fA-F]+\\b|\\b\\d+(\\.\\d+)?\\b")), numberFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("\"(?:\\\\.|[^\"\\\\])*\"|'(?:\\\\.|[^'\\\\])*'")), stringFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("//[^\n]*")), commentFmt});
        m_hasMultiLineComments = true;
        m_multiLineCommentFormat = commentFmt;
        m_commentStart = QRegularExpression(QStringLiteral("/\\*"));
        m_commentEnd = QRegularExpression(QStringLiteral("\\*/"));
        return;
    }

    if (m_language == Language::Python) {
        const QStringList keywords = {
            QStringLiteral("and"), QStringLiteral("as"), QStringLiteral("assert"),
            QStringLiteral("async"), QStringLiteral("await"), QStringLiteral("break"),
            QStringLiteral("class"), QStringLiteral("continue"), QStringLiteral("def"),
            QStringLiteral("del"), QStringLiteral("elif"), QStringLiteral("else"),
            QStringLiteral("except"), QStringLiteral("False"), QStringLiteral("finally"),
            QStringLiteral("for"), QStringLiteral("from"), QStringLiteral("global"),
            QStringLiteral("if"), QStringLiteral("import"), QStringLiteral("in"),
            QStringLiteral("is"), QStringLiteral("lambda"), QStringLiteral("None"),
            QStringLiteral("nonlocal"), QStringLiteral("not"), QStringLiteral("or"),
            QStringLiteral("pass"), QStringLiteral("raise"), QStringLiteral("return"),
            QStringLiteral("True"), QStringLiteral("try"), QStringLiteral("while"),
            QStringLiteral("with"), QStringLiteral("yield")
        };
        m_rules.push_back({QRegularExpression(QStringLiteral("\\b(%1)\\b").arg(keywords.join(QLatin1Char('|')))), keywordFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("@[A-Za-z_][A-Za-z0-9_.]*")), preprocFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("\\b\\d+(\\.\\d+)?\\b")), numberFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("\"(?:\\\\.|[^\"\\\\])*\"|'(?:\\\\.|[^'\\\\])*'")), stringFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("#[^\n]*")), commentFmt});
        return;
    }

    if (m_language == Language::Shell) {
        const QStringList keywords = {
            QStringLiteral("case"), QStringLiteral("do"), QStringLiteral("done"),
            QStringLiteral("elif"), QStringLiteral("else"), QStringLiteral("esac"),
            QStringLiteral("export"), QStringLiteral("fi"), QStringLiteral("for"),
            QStringLiteral("function"), QStringLiteral("if"), QStringLiteral("in"),
            QStringLiteral("local"), QStringLiteral("return"), QStringLiteral("set"),
            QStringLiteral("then"), QStringLiteral("until"), QStringLiteral("while")
        };
        m_rules.push_back({QRegularExpression(QStringLiteral("\\b(%1)\\b").arg(keywords.join(QLatin1Char('|')))), keywordFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("\\$\\{?[A-Za-z_][A-Za-z0-9_]*\\}?")), keyFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("\"(?:\\\\.|[^\"\\\\])*\"|'[^']*'")), stringFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("#[^\n]*")), commentFmt});
        return;
    }

    if (m_language == Language::Json) {
        m_rules.push_back({QRegularExpression(QStringLiteral("\"(?:\\\\.|[^\"\\\\])*\"(?=\\s*:)")), keyFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral(":\\s*\"(?:\\\\.|[^\"\\\\])*\"")), stringFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("\\b(true|false|null)\\b")), keywordFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("-?\\b\\d+(\\.\\d+)?([eE][+-]?\\d+)?\\b")), numberFmt});
        return;
    }

    if (m_language == Language::Markdown) {
        m_rules.push_back({QRegularExpression(QStringLiteral("^#{1,6}\\s+.*$")), headingFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("^\\s*(```|~~~).*$")), codeFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("`[^`]+`")), codeFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("\\*\\*[^*]+\\*\\*")), keywordFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("^\\s*>.*$")), commentFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("\\[[^\\]]+\\]\\([^)]+\\)")), preprocFmt});
        return;
    }

    if (m_language == Language::Config) {
        m_rules.push_back({QRegularExpression(QStringLiteral("^\\s*\\[[^\\]]+\\]")), headingFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("^\\s*[A-Za-z0-9_.-]+(?=\\s*[=:])")), keyFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("\\b(true|false|ON|OFF|YES|NO)\\b")), keywordFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("\"(?:\\\\.|[^\"\\\\])*\"")), stringFmt});
        m_rules.push_back({QRegularExpression(QStringLiteral("(#|;)[^\n]*")), commentFmt});
        return;
    }
}

void QuickLookHighlighter::highlightBlock(const QString &text) {
    for (const Rule &rule : std::as_const(m_rules)) {
        auto it = rule.pattern.globalMatch(text);
        while (it.hasNext()) {
            const QRegularExpressionMatch match = it.next();
            setFormat(match.capturedStart(), match.capturedLength(), rule.format);
        }
    }

    if (!m_hasMultiLineComments) {
        return;
    }

    setCurrentBlockState(0);
    int startIndex = (previousBlockState() != 1)
        ? text.indexOf(m_commentStart)
        : 0;

    while (startIndex >= 0) {
        const QRegularExpressionMatch endMatch = m_commentEnd.match(text, startIndex);
        const int endIndex = endMatch.capturedStart();
        int commentLength = 0;
        if (endIndex == -1) {
            setCurrentBlockState(1);
            commentLength = text.length() - startIndex;
        } else {
            commentLength = endIndex - startIndex + endMatch.capturedLength();
        }
        setFormat(startIndex, commentLength, m_multiLineCommentFormat);
        startIndex = text.indexOf(m_commentStart, startIndex + commentLength);
    }
}
