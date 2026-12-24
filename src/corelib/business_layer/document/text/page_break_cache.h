#pragma once

#include <business_layer/templates/text_template.h>

#include <QTextBlock>
#include <QTextDocument>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <limits>

namespace BusinessLayer {

struct PageBreakBlock
{
    qreal height = std::numeric_limits<qreal>::quiet_NaN();
    qreal top = std::numeric_limits<qreal>::quiet_NaN();
    TextParagraphType type = TextParagraphType::Undefined;
    bool isCorrection = false;

    bool isValid() const
    {
        return !std::isnan(height) && !std::isnan(top);
    }
};

// One pass of the page-break corrector. Both the edit and the corrector
// itself can insert/remove blocks. Locate an unchanged page relative to
// the end of the document, not by its original absolute block number.
class PageBreakPass
{
public:
    PageBreakPass(QTextDocument* document, QVector<PageBreakBlock>& items, int& completedCount,
                  int position, int changed)
        : m_document(document)
        , m_items(items)
        , m_completedCount(completedCount)
        , m_oldCount(completedCount)
    {
        // An aborted pass must not supply checkpoints for the next edit.
        m_completedCount = 0;
        if (position < 0 || changed <= 0 || m_oldCount <= 0 || m_oldCount > items.size()
            || !document->rootFrame()->childFrames().isEmpty()) {
            return;
        }

        m_suffixLength = document->characterCount() - position - changed;
        if (m_suffixLength > 0 && m_oldCount != document->blockCount()) {
            // Keep the old entries while the forward pass overwrites them.
            m_previous = items;
        }
    }

    // Start on a previously completed page before the edit. Avoid a
    // partially invalidated entry and leave room for heading look-behind.
    QTextBlock start(int position) const
    {
        if (m_suffixLength > 0) {
            auto block = m_document->findBlock(position);
            for (int i = 0; i < 3 && block.isValid(); ++i) {
                block = block.previous();
            }
            for (; block.isValid(); block = block.previous()) {
                const int index = block.blockNumber();
                if (index >= m_oldCount || !block.isVisible()) {
                    continue;
                }
                const auto& item = m_items.at(index);
                if (item.isValid() && !item.isCorrection && qFuzzyIsNull(item.top)) {
                    return block;
                }
            }
        }
        return m_document->begin();
    }

    bool reusePage(const QTextBlock& block, int index, qreal height, qreal top,
                   TextParagraphType type)
    {
        if (m_suffixLength <= 0 || !qFuzzyIsNull(top)
            || m_document->characterCount() - block.position() >= m_suffixLength
            || index != block.blockNumber()) {
            return false;
        }
        const int count = m_document->blockCount();
        const int oldIndex = index + m_oldCount - count;
        if (oldIndex < 0 || oldIndex >= m_oldCount || count > m_items.size()
            || (m_previous.isEmpty() && oldIndex != index)) {
            return false;
        }
        const auto& old = m_previous.isEmpty() ? m_items : m_previous;
        const auto& item = old.at(oldIndex);
        if (!item.isValid() || !qFuzzyIsNull(item.top) || item.type != type
            || !qFuzzyCompare(item.height, height) || item.isCorrection) {
            return false;
        }
        if (!m_previous.isEmpty()) {
            std::copy(m_previous.cbegin() + oldIndex, m_previous.cbegin() + m_oldCount,
                      m_items.begin() + index);
        }
        m_completedCount = count;
        return true;
    }

    bool unchangedBlockCount() const
    {
        return m_document->blockCount() == m_oldCount;
    }

    void finish(int index)
    {
        if (index == m_document->blockCount()) {
            m_completedCount = index;
        }
    }

private:
    QTextDocument* m_document;
    QVector<PageBreakBlock>& m_items;
    int& m_completedCount;
    const int m_oldCount;
    int m_suffixLength = 0;
    QVector<PageBreakBlock> m_previous;
};

} // namespace BusinessLayer
