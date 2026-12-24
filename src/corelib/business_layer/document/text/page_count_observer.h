#pragma once

#include <utils/3rd_party/qt_text_layout/paged_text_layout.h>

#include <QTextDocument>

namespace BusinessLayer {

// A synchronous contentsChanged handler calling pageCount() would finish
// the whole layout on every keystroke. Publish the exact count when ready.
template<typename Update>
void observePageCount(QTextDocument* document, Update update)
{
    QObject::connect(document, &QTextDocument::contentsChanged, document, [document, update] {
        auto* layout = qobject_cast<Starc::PagedTextLayout*>(document->documentLayout());
        if (!layout || !layout->hasDeferredLayout()) {
            update();
        }
    });
    QObject::connect(document, &QTextDocument::documentLayoutChanged, document, [document, update] {
        if (auto* layout = qobject_cast<Starc::PagedTextLayout*>(document->documentLayout())) {
            QObject::connect(layout, &QAbstractTextDocumentLayout::pageCountChanged, document,
                             update);
        }
    });
}

} // namespace BusinessLayer
