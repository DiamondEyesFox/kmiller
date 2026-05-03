#include "SymlinkItemDelegate.h"

#include <QStyleOptionViewItem>

SymlinkItemDelegate::SymlinkItemDelegate(LinkStateResolver resolver, QObject *parent)
    : QStyledItemDelegate(parent),
      m_resolver(std::move(resolver)) {
}

QString SymlinkItemDelegate::decoratedText(const QString &text, LinkState state, int column) {
    if (column != 0 || text.isEmpty() || state == LinkState::None) {
        return text;
    }
    if (state == LinkState::BrokenLink) {
        return QStringLiteral("%1 [broken link]").arg(text);
    }
    return QStringLiteral("%1 [link]").arg(text);
}

void SymlinkItemDelegate::initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const {
    QStyledItemDelegate::initStyleOption(option, index);
    const LinkState state = m_resolver ? m_resolver(index) : LinkState::None;
    option->text = decoratedText(option->text, state, index.column());
}
