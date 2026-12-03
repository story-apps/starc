#pragma once

#include <QModelIndex>

#include <functional>
#include <memory>

class QByteArray;

namespace BusinessLayer {
class TextModel;
}

namespace Ui {

class IDocumentView;

struct HistoricalDocumentView {
    BusinessLayer::TextModel* model = nullptr;
    IDocumentView* editor = nullptr;
    QModelIndex cursorIndex;
};

/**
 * @brief Дополнительный интерфейс редакторов с поддержкой истории версий
 */
class IDocumentVersionsView
{
public:
    using CreateVersionModel = std::function<std::unique_ptr<BusinessLayer::TextModel>(
        BusinessLayer::TextModel*, const QByteArray&)>;

    virtual ~IDocumentVersionsView() = default;
    virtual void configureDocumentVersions(bool _available,
                                           const CreateVersionModel& _createModel) = 0;
    virtual HistoricalDocumentView historicalDocumentView() const = 0;
};

} // namespace Ui
