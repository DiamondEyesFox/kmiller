#include "SymlinkItemDelegate.h"

#include <QColor>
#include <QStyleOptionViewItem>

SymlinkItemDelegate::SymlinkItemDelegate(LinkStateResolver resolver, QObject *parent)
    : QStyledItemDelegate(parent),
      m_resolver(std::move(resolver)) {
}

QString SymlinkItemDelegate::decoratedText(const QString &text, LinkState state, int column) {
    if (column != 0 || text.isEmpty()) {
        return text;
    }
    if (state == LinkState::BrokenLink) {
        return QStringLiteral("%1 [broken link]").arg(text);
    }
    return text;
}

bool SymlinkItemDelegate::isItalicForState(LinkState state, int column) {
    return column == 0 && state != LinkState::None;
}

void SymlinkItemDelegate::initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const {
    QStyledItemDelegate::initStyleOption(option, index);
    const LinkState state = m_resolver ? m_resolver(index) : LinkState::None;
    option->text = decoratedText(option->text, state, index.column());
    if (isItalicForState(state, index.column())) {
        option->font.setItalic(true);
        if (state == LinkState::BrokenLink) {
            option->palette.setColor(QPalette::Text, QColor(QStringLiteral("#e06c75")));
        }
    }
}
