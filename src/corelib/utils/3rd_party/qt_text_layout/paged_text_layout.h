// Copyright (C) 2016 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only

#pragma once

#include <QHash>
#include <QPointer>

#include "QtGui/qabstracttextdocumentlayout.h"
#include "QtGui/qtextoption.h"
#include "QtGui/qtextobject.h"

QT_BEGIN_NAMESPACE

class QTextListFormat;
class QTextTableCell;
namespace Starc {
class PagedTextLayoutPrivate;
class PageBreakCorrection;

class PagedTextLayout : public QAbstractTextDocumentLayout
{
    Q_DECLARE_PRIVATE(PagedTextLayout)
    Q_OBJECT
    Q_PROPERTY(int cursorWidth READ cursorWidth WRITE setCursorWidth)
    Q_PROPERTY(qreal idealWidth READ idealWidth)
    Q_PROPERTY(bool contentHasAlignment READ contentHasAlignment)
public:
    explicit PagedTextLayout(QTextDocument *doc, bool dialogueTables = false);

    // Keep Qt's table/frame bookkeeping active during a model reload.
    // Only the final document needs to be laid out.
    class DialogueLoad {
        Q_DISABLE_COPY(DialogueLoad)
    public:
        explicit DialogueLoad(QTextDocument *document);
        ~DialogueLoad();
    private:
        QPointer<PagedTextLayout> layout;
    };

    // from the abstract layout
    void draw(QPainter *painter, const PaintContext &context) override;
    int hitTest(const QPointF &point, Qt::HitTestAccuracy accuracy) const override;

    int pageCount() const override;
    QSizeF documentSize() const override;

    void setCursorWidth(int width);
    int cursorWidth() const;

    // internal, to support the ugly FixedColumnWidth wordwrap mode in QTextEdit
    void setFixedColumnWidth(int width);

    // internal for QTextEdit's NoWrap mode
    void setViewport(const QRectF &viewport);

    virtual QRectF frameBoundingRect(QTextFrame *frame) const override;
    virtual QRectF blockBoundingRect(const QTextBlock &block) const override;
    QRectF tableBoundingRect(QTextTable *table) const;
    QRectF tableCellBoundingRect(QTextTable *table, const QTextTableCell &cell) const;

    // ####
    // During a local reflow dynamic sizes describe the last complete document.
    // The regular documentSize() and pageCount() remain synchronous.
    bool hasDeferredLayout() const;
    int layoutStatus() const;
    int dynamicPageCount() const;
    QSizeF dynamicDocumentSize() const;
    void ensureLayouted(qreal);

    qreal idealWidth() const;

    bool contentHasAlignment() const;

protected:
    void documentChanged(int from, int oldLength, int length) override;
    void resizeInlineObject(QTextInlineObject item, int posInDocument, const QTextFormat &format) override;
    void positionInlineObject(QTextInlineObject item, int posInDocument, const QTextFormat &format) override;
    void drawInlineObject(QPainter *p, const QRectF &rect, QTextInlineObject item,
                          int posInDocument, const QTextFormat &format) override;
    virtual void timerEvent(QTimerEvent *e) override;
private:
    friend class PageBreakCorrection;
    QRectF doLayout(int from, int oldLength, int length,
                    const QVector<QTextBlock> *measure = nullptr);
    void layoutFinished();
};

// A corrector's edit block can coalesce a handful of distant changes into
// one large contentsChange. Share verified, untouched paragraphs only for
// the lifetime of that transaction and only with this document's observers.
class PageBreakCorrection
{
    Q_DISABLE_COPY(PageBreakCorrection)
public:
    explicit PageBreakCorrection(QTextDocument *document);
    ~PageBreakCorrection();

    static PageBreakCorrection *current(const QTextDocument *document);
    void remember(const QTextBlock &block);
    void invalidate(const QTextBlock &block);
    bool canReuse(const QTextBlock &block) const;

private:
    struct Entry {
        QTextBlock block;
        const QTextBlockUserData *data;
        int revision;
        int length;
        int blockFormat;
        int charFormat;
        int fragmentFormat;
    };
    QPointer<PagedTextLayout> m_layout;
    QHash<const QTextLayout *, Entry> m_entries;
};

} // namespace Starc
QT_END_NAMESPACE
