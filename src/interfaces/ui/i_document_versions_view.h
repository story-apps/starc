#pragma once

#include <domain/starcloud_api.h>

#include <functional>
#include <memory>
#include <optional>

namespace BusinessLayer {
class TextModel;
}

namespace Ui {

class IDocumentView;

struct HistoricalDocumentView {
    BusinessLayer::TextModel* model = nullptr;
    IDocumentView* editor = nullptr;
};

struct DocumentVersionLoaders {
    using VersionsLoaded = std::function<void(std::optional<QVector<Domain::DocumentVersionInfo>>)>;
    using VersionLoaded = std::function<void(std::optional<QByteArray>)>;

    std::function<void(const QUuid&, VersionsLoaded)> loadVersions;
    std::function<void(qint64, const QUuid&, VersionLoaded)> loadVersion;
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
    virtual void setDocumentVersionLoaders(const DocumentVersionLoaders& _loaders,
                                          const CreateVersionModel& _createModel,
                                          const std::function<void()>& _viewChanged = {}) = 0;
    virtual HistoricalDocumentView historicalDocumentView() const = 0;
};

} // namespace Ui
