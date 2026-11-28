#pragma once

#include <QModelIndex>
#include <QStyledItemDelegate>

#include <functional>

class SymlinkItemDelegate : public QStyledItemDelegate {
    Q_OBJECT

public:
    enum class LinkState {
        None,
        Link,
        BrokenLink
    };

    using LinkStateResolver = std::function<LinkState(const QModelIndex &)>;

    explicit SymlinkItemDelegate(LinkStateResolver resolver, QObject *parent = nullptr);

    static QString decoratedText(const QString &text, LinkState state, int column);
    static bool isItalicForState(LinkState state, int column);

protected:
    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override;

private:
    LinkStateResolver m_resolver;
};
