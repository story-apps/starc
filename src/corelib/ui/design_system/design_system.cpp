#include "design_system.h"

#include <utils/helpers/color_helper.h>

#include <QApplication>
#include <QColor>
#include <QEvent>
#include <QFont>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QIcon>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMarginsF>
#include <QPixmap>
#include <QPointF>
#include <QScreen>
#include <QSet>
#include <QSizeF>

#ifdef Q_OS_ANDROID
#include <QAndroidJniObject>
#endif


namespace Ui {

class DesignSystem::Color::Implementation
{
public:
    Implementation();

    QColor primary;
    QColor accent;
    QColor background;
    QColor surface;
    QColor error;
    QColor shadow;
    QColor onPrimary;
    QColor onAccent;
    QColor onBackground;
    QColor onSurface;
    QColor onError;
    QColor onShadow;

    QColor textEditor;
    QColor onTextEditor;

    QColor success;
    QColor warning;
    QColor onSuccess;
    QColor onWarning;
};

DesignSystem::Color::Implementation::Implementation()
{
    primary = QColor("#323740");
    accent = QColor("#448aff");
    background = QColor("#ffffff");
    surface = QColor("#f3f3f3");
    error = QColor("#b00020");
    shadow = QColor("#000000");
    shadow.setAlphaF(0.36);
    onPrimary = QColor("#ffffff");
    onAccent = QColor("#ffffff");
    onBackground = QColor("#000000");
    onSurface = QColor("#000000");
    onError = QColor("#ffffff");
    onShadow = QColor("#ffffff");

    textEditor = background;
    onTextEditor = onBackground;

    success = QColor("#01B278");
    warning = QColor("#F3BC2F");
    onSuccess = onError;
    onWarning = onError;
}


// **


DesignSystem::Color::Color(const DesignSystem::Color& _rhs)
    : d(new Implementation(*_rhs.d))
{
}

DesignSystem::Color::Color(const QString& _color)
    : d(new Implementation)
{
    int startIndex = 0;
    auto nextColor = [_color, &startIndex] {
        const int length = 6;
        const auto color = _color.mid(startIndex, length);
        if (color.isEmpty()) {
            return QString();
        }

        startIndex += length;
        return "#" + color;
    };
    setPrimary(nextColor());
    setOnPrimary(nextColor());
    setAccent(nextColor());
    setOnAccent(nextColor());
    setBackground(nextColor());
    setOnBackground(nextColor());
    setSurface(nextColor());
    setOnSurface(nextColor());
    setError(nextColor());
    setOnError(nextColor());
    setShadow(nextColor());
    setOnShadow(nextColor());
    setTextEditor(nextColor());
    setOnTextEditor(nextColor());
    if (startIndex >= _color.length()) {
        return;
    }
    setSuccess(nextColor());
    setWarning(nextColor());
    setOnSuccess(nextColor());
    setOnWarning(nextColor());
}

DesignSystem::Color& DesignSystem::Color::operator=(const DesignSystem::Color& _rhs)
{
    if (&_rhs == this) {
        return *this;
    }

    d.reset(new Implementation(*_rhs.d));
    return *this;
}

QString DesignSystem::Color::toString() const
{
    QString colorsString;
    colorsString += d->primary.name();
    colorsString += d->onPrimary.name();
    colorsString += d->accent.name();
    colorsString += d->onAccent.name();
    colorsString += d->background.name();
    colorsString += d->onBackground.name();
    colorsString += d->surface.name();
    colorsString += d->onSurface.name();
    colorsString += d->error.name();
    colorsString += d->onError.name();
    colorsString += d->shadow.name();
    colorsString += d->onShadow.name();
    colorsString += d->textEditor.name();
    colorsString += d->onTextEditor.name();
    colorsString += d->success.name();
    colorsString += d->warning.name();
    colorsString += d->onSuccess.name();
    colorsString += d->onWarning.name();
    return colorsString.remove('#');
}

DesignSystem::Color::~Color() = default;

const QColor& DesignSystem::Color::primary() const
{
    return d->primary;
}

const QColor& DesignSystem::Color::accent() const
{
    return d->accent;
}

const QColor& DesignSystem::Color::background() const
{
    return d->background;
}

const QColor& DesignSystem::Color::surface() const
{
    return d->surface;
}

const QColor& DesignSystem::Color::error() const
{
    return d->error;
}

const QColor& DesignSystem::Color::shadow() const
{
    return d->shadow;
}

const QColor& DesignSystem::Color::onPrimary() const
{
    return d->onPrimary;
}

const QColor& DesignSystem::Color::onAccent() const
{
    return d->onAccent;
}

const QColor& DesignSystem::Color::onBackground() const
{
    return d->onBackground;
}

const QColor& DesignSystem::Color::onSurface() const
{
    return d->onSurface;
}

const QColor& DesignSystem::Color::onError() const
{
    return d->onError;
}

const QColor& DesignSystem::Color::onShadow() const
{
    return d->onShadow;
}

const QColor& DesignSystem::Color::textEditor() const
{
    return d->textEditor;
}

const QColor& DesignSystem::Color::onTextEditor() const
{
    return d->onTextEditor;
}

const QColor& DesignSystem::Color::success() const
{
    return d->success;
}

const QColor& DesignSystem::Color::warning() const
{
    return d->warning;
}

const QColor& DesignSystem::Color::onSuccess() const
{
    return d->onSuccess;
}

const QColor& DesignSystem::Color::onWarning() const
{
    return d->onWarning;
}

void DesignSystem::Color::setPrimary(const QColor& _color)
{
    d->primary = _color;
}

void DesignSystem::Color::setAccent(const QColor& _color)
{
    d->accent = _color;
}

void DesignSystem::Color::setBackground(const QColor& _color)
{
    d->background = _color;
}

void DesignSystem::Color::setSurface(const QColor& _color)
{
    d->surface = _color;
}

void DesignSystem::Color::setError(const QColor& _color)
{
    d->error = _color;
}

void DesignSystem::Color::setShadow(const QColor& _color)
{
    d->shadow = _color;

    if (d->shadow.alphaF() < 1.0) {
        return;
    }

    //
    // Если прозрачность не задана, настроим её вручную в зависимости от цвета фона темы
    //
    d->shadow.setAlphaF(ColorHelper::isColorLight(d->surface) ? 0.36 : 0.68);
}

void DesignSystem::Color::setOnPrimary(const QColor& _color)
{
    d->onPrimary = _color;
}

void DesignSystem::Color::setOnAccent(const QColor& _color)
{
    d->onAccent = _color;
}

void DesignSystem::Color::setOnBackground(const QColor& _color)
{
    d->onBackground = _color;
}

void DesignSystem::Color::setOnSurface(const QColor& _color)
{
    d->onSurface = _color;
}

void DesignSystem::Color::setOnError(const QColor& _color)
{
    d->onError = _color;
}

void DesignSystem::Color::setOnShadow(const QColor& _color)
{
    d->onShadow = _color;
}

void DesignSystem::Color::setTextEditor(const QColor& _color)
{
    d->textEditor = _color;
}

void DesignSystem::Color::setOnTextEditor(const QColor& _color)
{
    d->onTextEditor = _color;
}

void DesignSystem::Color::setSuccess(const QColor& _color)
{
    d->success = _color;
}

void DesignSystem::Color::setWarning(const QColor& _color)
{
    d->warning = _color;
}

void DesignSystem::Color::setOnSuccess(const QColor& _color)
{
    d->onSuccess = _color;
}

void DesignSystem::Color::setOnWarning(const QColor& _color)
{
    d->onWarning = _color;
}

DesignSystem::Color::Color()
    : d(new Implementation)
{
}


// ****


class DesignSystem::Font::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor);

    QFont h1;
    QFont h2;
    QFont h3;
    QFont h4;
    QFont h5;
    QFont h6;
    QFont subtitle1;
    QFont subtitle2;
    QFont body1;
    QFont body2;
    QFont button;
    QFont caption;
    QFont overline;

    QFont iconsSmall = QFont("Material Design Icons");
    QFont iconsMid = QFont("Material Design Icons");
    QFont iconsBig = QFont("Material Design Icons");
    QFont iconsForEditors = QFont("Material Design Icons");
    QFont brandsMid = QFont("Font Awesome 6 Brands");
    QFont brandsBig = QFont("Font Awesome 6 Brands");
};

DesignSystem::Font::Implementation::Implementation(qreal _scaleFactor)
{
    QStringList fontFamilies = { QLatin1String("Roboto") };
    switch (QLocale().language()) {
    case QLocale::Arabic:
    case QLocale::Persian: {
        fontFamilies.prepend(QLatin1String("Noto Sans"));
        fontFamilies.prepend(QLatin1String("Noto Sans Arabic"));
        break;
    }

    case QLocale::Chinese: {
        fontFamilies.prepend(QLatin1String("Noto Sans"));
        fontFamilies.prepend(QLatin1String("Noto Sans CJK SC"));
        fontFamilies.prepend(QLatin1String("Noto Sans SC"));
        break;
    }

    case QLocale::Hebrew: {
        fontFamilies.prepend(QLatin1String("Noto Sans"));
        fontFamilies.prepend(QLatin1String("Noto Sans Hebrew"));
        break;
    }

    case QLocale::Hindi: {
        fontFamilies.prepend(QLatin1String("Noto Sans"));
        break;
    }

    case QLocale::Kannada: {
        fontFamilies.prepend(QLatin1String("Noto Sans"));
        fontFamilies.prepend(QLatin1String("Noto Sans Kannada"));
        break;
    }

    case QLocale::Tamil: {
        fontFamilies.prepend(QLatin1String("Noto Sans"));
        fontFamilies.prepend(QLatin1String("Noto Sans Tamil"));
        break;
    }

    case QLocale::Telugu: {
        fontFamilies.prepend(QLatin1String("Noto Sans"));
        fontFamilies.prepend(QLatin1String("Noto Sans Telugu"));
        break;
    }

    case QLocale::Korean: {
        fontFamilies.prepend(QLatin1String("Noto Sans"));
        fontFamilies.prepend(QLatin1String("Noto Sans KR"));
        break;
    }

    default: {
        break;
    }
    }

    fontFamilies.append("Apple Color Emoji");
    fontFamilies.append("Noto Color Emoji");

    // Bind UI fonts to the screen, as QPainter does. AA_Use96Dpi defines the
    // document's base units, while widget paint devices retain their own DPI.
    // Keeping that context in the font makes UI measurements include the same
    // absolute letter spacing as widget painting.
    QImage screenDevice(1, 1, QImage::Format_ARGB32_Premultiplied);
    if (const auto screen = QGuiApplication::primaryScreen()) {
        screenDevice.setDotsPerMeterX(qRound(screen->logicalDotsPerInchX() / 0.0254));
        screenDevice.setDotsPerMeterY(qRound(screen->logicalDotsPerInchY() / 0.0254));
    }

    auto initFont = [_scaleFactor, fontFamilies,
                     &screenDevice](QFont::Weight _weight, QFont::Capitalization _capitalization,
                                    int _pixelSize, qreal _letterSpacing, QFont& _font) {
        _font.setFamily(fontFamilies.constFirst());
        _font.setFamilies(fontFamilies);
        _font.setWeight(_weight);
        _font.setCapitalization(_capitalization);
        _font.setPixelSize(static_cast<int>(_pixelSize * _scaleFactor));
        _font.setLetterSpacing(QFont::AbsoluteSpacing, _letterSpacing * _scaleFactor);
        _font = QFont(_font, &screenDevice);
    };

    initFont(QFont::Light, QFont::Capitalization::MixedCase, 96, -1.5, h1);
    initFont(QFont::Light, QFont::Capitalization::MixedCase, 60, -0.5, h2);
    initFont(QFont::Normal, QFont::Capitalization::MixedCase, 48, 0.0, h3);
    initFont(QFont::Normal, QFont::Capitalization::MixedCase, 34, 0.25, h4);
    initFont(QFont::Normal, QFont::Capitalization::MixedCase, 24, 0.0, h5);
    initFont(QFont::Medium, QFont::Capitalization::MixedCase, 20, 0.15, h6);
    initFont(QFont::Normal, QFont::Capitalization::MixedCase, 16, 0.15, subtitle1);
    initFont(QFont::Medium, QFont::Capitalization::MixedCase, 14, 0.1, subtitle2);
    initFont(QFont::Normal, QFont::Capitalization::MixedCase, 16, 0.5, body1);
    initFont(QFont::Normal, QFont::Capitalization::MixedCase, 14, 0.25, body2);
    initFont(QFont::Medium, QFont::Capitalization::AllUppercase, 14, 1.25, button);
    initFont(QFont::Normal, QFont::Capitalization::MixedCase, 12, 0.4, caption);
    initFont(QFont::Normal, QFont::Capitalization::AllUppercase, 10, 1.5, overline);

    iconsSmall.setPixelSize(static_cast<int>(16 * _scaleFactor));
    iconsMid.setPixelSize(static_cast<int>(24 * _scaleFactor));
    iconsBig.setPixelSize(static_cast<int>(36 * _scaleFactor));

    iconsForEditors.setPixelSize(
#ifdef Q_OS_WIN
        22
#else
        34
#endif
    );

    //
    // Стараемся сделать приближенным по размеру к iconsMid, iconsBig
    //
    brandsMid.setPixelSize(static_cast<int>(20 * _scaleFactor));
    brandsBig.setPixelSize(static_cast<int>(30 * _scaleFactor));
}

// **

DesignSystem::Font::~Font() = default;

QVector<QString> DesignSystem::Font::missedFonts() const
{
    QVector<QString> fontFamilies;
    switch (QLocale().language()) {
    case QLocale::Arabic:
    case QLocale::Persian: {
        fontFamilies.prepend(QLatin1String("Noto Sans Arabic"));
        break;
    }

    case QLocale::Chinese: {
        fontFamilies.prepend(QLatin1String("Noto Sans SC"));
        break;
    }

    case QLocale::Hebrew: {
        fontFamilies.prepend(QLatin1String("Noto Sans Hebrew"));
        break;
    }

    case QLocale::Tamil: {
        fontFamilies.prepend(QLatin1String("Noto Sans Tamil"));
        break;
    }

    case QLocale::Telugu: {
        fontFamilies.prepend(QLatin1String("Noto Sans Telugu"));
        break;
    }

    case QLocale::Korean: {
        fontFamilies.prepend(QLatin1String("Noto Sans KR"));
        break;
    }

    default: {
        break;
    }
    }

    fontFamilies.append("Noto Color Emoji");

    //
    // Ищем неустановленные шрифты
    //
    QFontDatabase fontDatabase;
    QVector<QString> missedFonts;
    for (int index = 0; index < fontFamilies.size(); ++index) {
        const auto& fontFamily = fontFamilies.at(index);
        if (!fontDatabase.hasFamily(fontFamily)) {
            missedFonts.append(fontFamily);
        }
    }
    return missedFonts;
}

const QFont& DesignSystem::Font::h1() const
{
    return d->h1;
}

const QFont& DesignSystem::Font::h2() const
{
    return d->h2;
}

const QFont& DesignSystem::Font::h3() const
{
    return d->h3;
}

const QFont& DesignSystem::Font::h4() const
{
    return d->h4;
}

const QFont& DesignSystem::Font::h5() const
{
    return d->h5;
}

const QFont& DesignSystem::Font::h6() const
{
    return d->h6;
}

const QFont& DesignSystem::Font::subtitle1() const
{
    return d->subtitle1;
}

const QFont& DesignSystem::Font::subtitle2() const
{
    return d->subtitle2;
}

const QFont& DesignSystem::Font::body1() const
{
    return d->body1;
}

const QFont& DesignSystem::Font::body2() const
{
    return d->body2;
}

const QFont& DesignSystem::Font::button() const
{
    return d->button;
}

const QFont& DesignSystem::Font::caption() const
{
    return d->caption;
}

const QFont& DesignSystem::Font::overline() const
{
    return d->overline;
}

const QFont& DesignSystem::Font::iconsSmall() const
{
    return d->iconsSmall;
}

const QFont& DesignSystem::Font::iconsMid() const
{
    return d->iconsMid;
}

const QFont& DesignSystem::Font::iconsBig() const
{
    return d->iconsBig;
}

const QFont& DesignSystem::Font::iconsForEditors() const
{
    return d->iconsForEditors;
}

const QFont& DesignSystem::Font::brandsMid() const
{
    return d->brandsMid;
}

const QFont& DesignSystem::Font::brandsBig() const
{
    return d->brandsBig;
}

DesignSystem::Font::Font(qreal _scaleFactor)
    : d(new Implementation(_scaleFactor))
{
}


// ****


class DesignSystem::Layout::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor, int _density);

    int density = 0;
    qreal px2 = 2.0;
    qreal px4 = 4.0;
    qreal px8 = 8.0;
    qreal px12 = 12.0;
    qreal px16 = 16.0;
    qreal px24 = 24.0;
    qreal px48 = 48.0;
    qreal px62 = 62.0;
    qreal topContentMargin = 72.0;
    qreal buttonsSpacing = 8.0;
};

DesignSystem::Layout::Implementation::Implementation(qreal _scaleFactor, int _density)
    : density(_density)
{
    if (density > 0) {
        //
        // Тут делаем кастомное изменение размера, чтобы симметрично изменять размеры, иначе, из-за
        // разницы в изменении (т.к. она фиксированная), отступы в делегатах выглядят странно,
        // учитывая арифметику между разными размерами
        //
        px2 /= 2.0;
        px4 /= 2.0;
        px8 /= 2.0;
        px12 /= 2.0;
        px16 /= 2.0;
        px24 /= 2.0;
        px48 /= 2.0;
        px62 /= 2.0;

        const auto delta = 4.0 * _scaleFactor * density;
        topContentMargin -= delta;
    }

    px2 *= _scaleFactor;
    px4 *= _scaleFactor;
    px8 *= _scaleFactor;
    px12 *= _scaleFactor;
    px16 *= _scaleFactor;
    px24 *= _scaleFactor;
    px48 *= _scaleFactor;
    px62 *= _scaleFactor;
    topContentMargin *= _scaleFactor;
    buttonsSpacing *= _scaleFactor;
}


// **


DesignSystem::Layout::~Layout() = default;

qreal DesignSystem::Layout::px(qreal _value) const
{
    return Ui::DesignSystem::scaleFactor() * (_value / (d->density == 0 ? 1.0 : 2.0));
}

qreal DesignSystem::Layout::px2() const
{
    return d->px2;
}

qreal DesignSystem::Layout::px4() const
{
    return d->px4;
}

qreal DesignSystem::Layout::px8() const
{
    return d->px8;
}

qreal DesignSystem::Layout::px12() const
{
    return d->px12;
}

qreal DesignSystem::Layout::px16() const
{
    return d->px16;
}

qreal DesignSystem::Layout::px24() const
{
    return d->px24;
}

qreal DesignSystem::Layout::px48() const
{
    return d->px48;
}

qreal DesignSystem::Layout::px62() const
{
    return d->px62;
}

qreal DesignSystem::Layout::topContentMargin() const
{
    return d->topContentMargin;
}

qreal DesignSystem::Layout::buttonsSpacing() const
{
    return d->buttonsSpacing;
}

DesignSystem::Layout::Layout(qreal _scaleFactor, int _density)
    : d(new Implementation(_scaleFactor, _density))
{
}


// ****


class DesignSystem::AppBar::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor, int _density);

    QMarginsF margins = { 16.0, 16.0, 16.0, 16.0 };
    QMarginsF bigIconMargins = { 0.0, 8.0, 16.0, 8.0 };
    qreal heightRegular = 56.0;
    QSizeF iconSize = { 24.0, 24.0 };
    QSizeF bigIconSize = { 40.0, 40.0 };
    qreal iconsSpacing = 24.0;
    qreal leftTitleMargin = 72.0;
    qreal shadowRadius = 12.0;
    QPointF shadowOffset = { 0.0, 3.0 };
};

DesignSystem::AppBar::Implementation::Implementation(qreal _scaleFactor, int _density)
{
    if (_density > 0) {
        const auto delta = 4.0 * _scaleFactor * _density;
        const auto halfDelta = delta / 2.0;
        margins.setTop(margins.top() - halfDelta);
        margins.setBottom(margins.bottom() - halfDelta);
        bigIconMargins.setTop(bigIconMargins.top() - halfDelta);
        bigIconMargins.setBottom(bigIconMargins.bottom() - halfDelta);
        heightRegular -= delta;
        iconsSpacing -= halfDelta;
        shadowOffset.setY(shadowOffset.y() / _density);
    }

    margins *= _scaleFactor;
    bigIconMargins *= _scaleFactor;
    heightRegular *= _scaleFactor;
    iconSize *= _scaleFactor;
    bigIconSize *= _scaleFactor;
    iconsSpacing *= _scaleFactor;
    leftTitleMargin *= _scaleFactor;
    shadowRadius *= _scaleFactor;
    shadowOffset *= _scaleFactor;
}

// **

DesignSystem::AppBar::~AppBar() = default;

QMarginsF DesignSystem::AppBar::margins() const
{
    return d->margins;
}

QMarginsF DesignSystem::AppBar::bigIconMargins() const
{
    return d->bigIconMargins;
}

qreal DesignSystem::AppBar::heightRegular() const
{
    return d->heightRegular;
}

QSizeF DesignSystem::AppBar::iconSize() const
{
    return d->iconSize;
}

QSizeF DesignSystem::AppBar::bigIconSize() const
{
    return d->bigIconSize;
}

qreal DesignSystem::AppBar::iconsSpacing() const
{
    return d->iconsSpacing;
}

qreal DesignSystem::AppBar::leftTitleMargin() const
{
    return d->leftTitleMargin;
}

qreal DesignSystem::AppBar::shadowRadius() const
{
    return d->shadowRadius;
}

QPointF DesignSystem::AppBar::shadowOffset() const
{
    return d->shadowOffset;
}

DesignSystem::AppBar::AppBar(qreal _scaleFactor, int _density)
    : d(new Implementation(_scaleFactor, _density))
{
}


// ****


class DesignSystem::ContextMenu::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor);

    QMarginsF margin = { 0.0, 8.0, 0.0, 8.0 };
};

DesignSystem::ContextMenu::Implementation::Implementation(qreal _scaleFactor)
{
    margin *= _scaleFactor;
}

// **


DesignSystem::ContextMenu::~ContextMenu() = default;

DesignSystem::ContextMenu::ContextMenu(qreal _scaleFactor)
    : d(new Implementation(_scaleFactor))
{
}

const QMarginsF& DesignSystem::ContextMenu::margins() const
{
    return d->margin;
}


// ****


class DesignSystem::Label::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor, int _density);

    QMarginsF margins = { 24.0, 24.0, 24.0, 24.0 };
};

DesignSystem::Label::Implementation::Implementation(qreal _scaleFactor, int _density)
{
    if (_density > 0) {
        const auto delta = 4.0 * _scaleFactor * _density;
        const auto halfDelta = delta / 2.0;
        margins.setTop(margins.top() - halfDelta);
        margins.setBottom(margins.bottom() - halfDelta);
    }

    margins *= _scaleFactor;
}


// **


DesignSystem::Label::~Label() = default;

const QMarginsF& DesignSystem::Label::margins() const
{
    return d->margins;
}

DesignSystem::Label::Label(qreal _scaleFactor, int _density)
    : d(new Implementation(_scaleFactor, _density))
{
}

// ****


class DesignSystem::Button::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor, int _density);

    qreal height = 38.0;
    qreal minimumWidth = 56.0;
    QMarginsF margins = { 16.0, 0.0, 16.0, 0.0 };
    qreal spacing = 16.0;
    QMarginsF shadowMargins = { 8.0, 8.0, 8.0, 10.0 };
    qreal minimumShadowBlurRadius = 8.0;
    qreal maximumShadowBlurRadius = 22.0;
    qreal borderRadius = 4.0;
    QSizeF iconSize = { 22.0, 22.0 };
};

DesignSystem::Button::Implementation::Implementation(qreal _scaleFactor, int _density)
{
    if (_density > 0) {
        const auto delta = 4.0 * _scaleFactor * _density;
        height -= delta;
    }

    height *= _scaleFactor;
    minimumWidth *= _scaleFactor;
    margins *= _scaleFactor;
    spacing *= _scaleFactor;
    shadowMargins *= _scaleFactor;
    minimumShadowBlurRadius *= _scaleFactor;
    maximumShadowBlurRadius *= _scaleFactor;
    borderRadius *= _scaleFactor;
    iconSize *= _scaleFactor;
}


// **


DesignSystem::Button::~Button() = default;

qreal DesignSystem::Button::height() const
{
    return d->height;
}

qreal DesignSystem::Button::minimumWidth() const
{
    return d->minimumWidth;
}

const QMarginsF& DesignSystem::Button::margins() const
{
    return d->margins;
}

qreal DesignSystem::Button::spacing() const
{
    return d->spacing;
}

const QMarginsF& DesignSystem::Button::shadowMargins() const
{
    return d->shadowMargins;
}

qreal DesignSystem::Button::minimumShadowBlurRadius() const
{
    return d->minimumShadowBlurRadius;
}

qreal DesignSystem::Button::maximumShadowBlurRadius() const
{
    return d->maximumShadowBlurRadius;
}

qreal DesignSystem::Button::borderRadius() const
{
    return d->borderRadius;
}

const QSizeF& DesignSystem::Button::iconSize() const
{
    return d->iconSize;
}

DesignSystem::Button::Button(qreal _scaleFactor, int _density)
    : d(new Implementation(_scaleFactor, _density))
{
}


// ****


class DesignSystem::IconButton::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor, int _density);

    QSizeF size = { 48.0, 48.0 };
    QMarginsF margins = { 12.0, 12.0, 12.0, 12.0 };
    QSizeF iconSize = { 24.0, 24.0 };
};

DesignSystem::IconButton::Implementation::Implementation(qreal _scaleFactor, int _density)
{
    if (_density > 0) {
        const auto delta = 4.0 * _scaleFactor * _density;
        const auto halfDelta = delta / 2.0;
        size.setHeight(size.height() - delta);
        size.setWidth(size.width() - delta);
        margins.setTop(margins.top() - halfDelta);
        margins.setBottom(margins.bottom() - halfDelta);
    }

    size *= _scaleFactor;
    margins *= _scaleFactor;
    iconSize *= _scaleFactor;
}


// **


DesignSystem::IconButton::~IconButton() = default;

const QSizeF& DesignSystem::IconButton::size() const
{
    return d->size;
}

const QMarginsF& DesignSystem::IconButton::margins() const
{
    return d->margins;
}

const QSizeF& DesignSystem::IconButton::iconSize() const
{
    return d->iconSize;
}

DesignSystem::IconButton::IconButton(qreal _scaleFactor, int _density)
    : d(new Implementation(_scaleFactor, _density))
{
}


// ****


class DesignSystem::RadioButton::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor, int _density);

    qreal height = 48.0;
    QMarginsF margins = { 24.0, 13.0, 24.0, 13.0 };
    QSizeF iconSize = { 22.0, 22.0 };
    qreal spacing = 16.0;
};

DesignSystem::RadioButton::Implementation::Implementation(qreal _scaleFactor, int _density)
{
    if (_density > 0) {
        const auto delta = 4.0 * _scaleFactor * _density;
        const auto halfDelta = delta / 2.0;
        height -= delta;
        margins.setTop(margins.top() - halfDelta);
        margins.setBottom(margins.bottom() - halfDelta);
    }

    height *= _scaleFactor;
    margins *= _scaleFactor;
    iconSize *= _scaleFactor;
    spacing *= _scaleFactor;
}

// **

DesignSystem::RadioButton::~RadioButton() = default;

qreal DesignSystem::RadioButton::height() const
{
    return d->height;
}

const QMarginsF& DesignSystem::RadioButton::margins() const
{
    return d->margins;
}

const QSizeF& DesignSystem::RadioButton::iconSize() const
{
    return d->iconSize;
}

qreal DesignSystem::RadioButton::spacing() const
{
    return d->spacing;
}

DesignSystem::RadioButton::RadioButton(qreal _scaleFactor, int _density)
    : d(new Implementation(_scaleFactor, _density))
{
}


// ****


class DesignSystem::CheckBox::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor, int _density);

    qreal height = 22.0;
    QMarginsF margins = { 24.0, 13.0, 24.0, 13.0 };
    QSizeF iconSize = { 22.0, 22.0 };
    qreal spacing = 16.0;
};

DesignSystem::CheckBox::Implementation::Implementation(qreal _scaleFactor, int _density)
{
    // 2 для компактного и 0 для обычного
    if (_density > 0) {
        const auto delta = 4.0 * _scaleFactor * _density;
        const auto halfDelta = delta / 2.0;
        height -= delta;
        margins.setTop(margins.top() - halfDelta);
        margins.setBottom(margins.bottom() - halfDelta);
    }

    height *= _scaleFactor;
    margins *= _scaleFactor;
    iconSize *= _scaleFactor;
    spacing *= _scaleFactor;
}

// **

DesignSystem::CheckBox::~CheckBox() = default;

qreal DesignSystem::CheckBox::height() const
{
    return d->height;
}

const QMarginsF& DesignSystem::CheckBox::margins() const
{
    return d->margins;
}

const QSizeF& DesignSystem::CheckBox::iconSize() const
{
    return d->iconSize;
}

qreal DesignSystem::CheckBox::spacing() const
{
    return d->spacing;
}

DesignSystem::CheckBox::CheckBox(qreal _scaleFactor, int _density)
    : d(new Implementation(_scaleFactor, _density))
{
}


// ****


class DesignSystem::Toggle::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor);

    QSizeF trackSize = { 32.0, 14.0 };
    QSizeF tumblerSize = { 22.0, 22.0 };
    qreal tumblerOverflow = 4.0;
};

DesignSystem::Toggle::Implementation::Implementation(qreal _scaleFactor)
{
    trackSize *= _scaleFactor;
    tumblerSize *= _scaleFactor;
    tumblerOverflow *= _scaleFactor;
}

// **

DesignSystem::Toggle::~Toggle() = default;

QSizeF DesignSystem::Toggle::trackSize() const
{
    return d->trackSize;
}

QSizeF DesignSystem::Toggle::tumblerSize() const
{
    return d->tumblerSize;
}

qreal DesignSystem::Toggle::tumblerOverflow() const
{
    return d->tumblerOverflow;
}

DesignSystem::Toggle::Toggle(qreal _scaleFactor)
    : d(new Implementation(_scaleFactor))
{
}


// ****


class DesignSystem::Slider::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor, int _density);

    qreal height = 48.0;
    qreal thumbRadius = 6.0;
    qreal trackHeight = 2.0;
    qreal unfilledPartOpacity = 0.24;
};

DesignSystem::Slider::Implementation::Implementation(qreal _scaleFactor, int _density)
{
    if (_density > 0) {
        const auto delta = 4.0 * _scaleFactor * _density;
        height -= delta;
    }

    height *= _scaleFactor;
    thumbRadius *= _scaleFactor;
    trackHeight *= _scaleFactor;
}


// **


DesignSystem::Slider::~Slider() = default;

qreal DesignSystem::Slider::height() const
{
    return d->height;
}

qreal DesignSystem::Slider::thumbRadius() const
{
    return d->thumbRadius;
}

qreal DesignSystem::Slider::trackHeight() const
{
    return d->trackHeight;
}

qreal DesignSystem::Slider::unfilledPartOpacity() const
{
    return d->unfilledPartOpacity;
}

DesignSystem::Slider::Slider(qreal _scaleFactor, int _density)
    : d(new Implementation(_scaleFactor, _density))
{
}


// ****


class DesignSystem::ProgressBar::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor);

    qreal linearTrackHeight = 2.0;
    qreal circularTrackHeight = 2.0;
    qreal unfilledPartOpacity = 0.24;
};

DesignSystem::ProgressBar::Implementation::Implementation(qreal _scaleFactor)
{
    linearTrackHeight *= _scaleFactor;
    circularTrackHeight *= _scaleFactor;
}


// **


DesignSystem::ProgressBar::~ProgressBar() = default;

qreal DesignSystem::ProgressBar::linearTrackHeight() const
{
    return d->linearTrackHeight;
}

qreal DesignSystem::ProgressBar::circularTrackHeight() const
{
    return d->circularTrackHeight;
}

qreal DesignSystem::ProgressBar::unfilledPartOpacity() const
{
    return d->unfilledPartOpacity;
}

DesignSystem::ProgressBar::ProgressBar(qreal _scaleFactor)
    : d(new Implementation(_scaleFactor))
{
}


// ****


class DesignSystem::TextField::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor, int _density);

    qreal backgroundInactiveColorOpacity = 0.06;
    qreal backgroundActiveColorOpacity = 0.1;
    qreal textColorOpacity = 0.4;
    QMarginsF contentsMargins = { 24.0, 0.0, 24.0, 0.0 };
    QMarginsF margins = { 12.0, 26.0, 12.0, 12.0 };
    QMarginsF marginsWithoutTitle = { 12.0, 18.0, 12.0, 18.0 };
    qreal borderRadius = 4.0;
    QPointF labelTopLeft = { 12.0, 6.0 };
    qreal iconTop = 16.0;
    QSizeF iconSize = { 24.0, 24.0 };
    qreal spacing = 12.0;
    qreal underlineHeight = 1.0;
    qreal underlineHeightInFocus = 2.0;
    qreal helperHeight = 20.0;
};

DesignSystem::TextField::Implementation::Implementation(qreal _scaleFactor, int _density)
{
    if (_density > 0) {
        const auto delta = 4.0 * _scaleFactor * _density;
        const auto halfDelta = delta / 2.0;
        margins.setTop(margins.top() - halfDelta);
        margins.setBottom(margins.bottom() - halfDelta);
        marginsWithoutTitle.setTop(marginsWithoutTitle.top() - halfDelta);
        marginsWithoutTitle.setBottom(marginsWithoutTitle.bottom() - halfDelta);
        labelTopLeft -= { 0.0, halfDelta };
        iconTop -= halfDelta;
    }

    contentsMargins *= _scaleFactor;
    margins *= _scaleFactor;
    marginsWithoutTitle *= _scaleFactor;
    borderRadius *= _scaleFactor;
    labelTopLeft *= _scaleFactor;
    iconTop *= _scaleFactor;
    iconSize *= _scaleFactor;
    spacing *= _scaleFactor;
    underlineHeight *= _scaleFactor;
    underlineHeightInFocus *= _scaleFactor;
    helperHeight *= _scaleFactor;
}

// **

DesignSystem::TextField::~TextField() = default;

qreal DesignSystem::TextField::backgroundInactiveColorOpacity() const
{
    return d->backgroundInactiveColorOpacity;
}

qreal DesignSystem::TextField::backgroundActiveColorOpacity() const
{
    return d->backgroundActiveColorOpacity;
}

qreal DesignSystem::TextField::textColorOpacity() const
{
    return d->textColorOpacity;
}

QMarginsF DesignSystem::TextField::contentsMargins() const
{
    return d->contentsMargins;
}

QMarginsF DesignSystem::TextField::margins(bool _withTitle) const
{
    return _withTitle ? d->margins : d->marginsWithoutTitle;
}

qreal DesignSystem::TextField::borderRadius() const
{
    return d->borderRadius;
}

QPointF DesignSystem::TextField::labelTopLeft() const
{
    return d->labelTopLeft;
}

qreal DesignSystem::TextField::iconTop() const
{
    return d->iconTop;
}

QSizeF DesignSystem::TextField::iconSize() const
{
    return d->iconSize;
}

qreal DesignSystem::TextField::spacing() const
{
    return d->spacing;
}

qreal DesignSystem::TextField::underlineHeight() const
{
    return d->underlineHeight;
}

qreal DesignSystem::TextField::underlineHeightInFocus() const
{
    return d->underlineHeightInFocus;
}

qreal DesignSystem::TextField::helperHeight() const
{
    return d->helperHeight;
}

DesignSystem::TextField::TextField(qreal _scaleFactor, int _density)
    : d(new Implementation(_scaleFactor, _density))
{
}


// ****


class DesignSystem::ScrollBar::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor, const Color& _color);

    QColor backgroundColor;
    QColor handleColor;
    QMarginsF margins = { 2.0, 2.0, 2.0, 2.0 };
    qreal minimumSize = 6.0;
    qreal maximumSize = 18.0;
    qreal minimumHandleLength = 26.0;
};

DesignSystem::ScrollBar::Implementation::Implementation(qreal _scaleFactor, const Color& _color)
{
    backgroundColor = _color.onSurface();
    backgroundColor.setAlphaF(0.08);
    handleColor = _color.onSurface();
    handleColor.setAlphaF(0.24);
    margins *= _scaleFactor;
    minimumSize *= _scaleFactor;
    maximumSize *= _scaleFactor;
}

// **

DesignSystem::ScrollBar::~ScrollBar() = default;

QColor DesignSystem::ScrollBar::backgroundColor() const
{
    return d->backgroundColor;
}

QColor DesignSystem::ScrollBar::handleColor() const
{
    return d->handleColor;
}

QMarginsF DesignSystem::ScrollBar::margins() const
{
    return d->margins;
}

qreal DesignSystem::ScrollBar::minimumSize() const
{
    return d->minimumSize;
}

qreal DesignSystem::ScrollBar::maximumSize() const
{
    return d->maximumSize;
}

qreal DesignSystem::ScrollBar::minimumHandleLength() const
{
    return d->minimumHandleLength;
}

DesignSystem::ScrollBar::ScrollBar(qreal _scaleFactor, const Color& _color)
    : d(new Implementation(_scaleFactor, _color))
{
}


// ****


class DesignSystem::FloatingToolBar::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor, int _density);

    QMarginsF margins = { 16.0, 16.0, 16.0, 16.0 };
    QMarginsF shadowMargins = { 14.0, 14.0, 14.0, 16.0 };
    qreal minimumShadowBlurRadius = 4.0;
    qreal maximumShadowBlurRadius = 28.0;
    qreal borderRadius = 4.0;
    qreal height = 56.0;
    QSizeF iconSize = { 24.0, 24.0 };
    qreal spacing = 24.0;
};

DesignSystem::FloatingToolBar::Implementation::Implementation(qreal _scaleFactor, int _density)
{
    if (_density > 0) {
        const auto delta = 4.0 * _scaleFactor * _density;
        const auto halfDelta = delta / 2.0;
        margins.setTop(margins.top() - halfDelta);
        margins.setBottom(margins.bottom() - halfDelta);
        height -= delta;
        spacing -= halfDelta;
    }

    margins *= _scaleFactor;
    shadowMargins *= _scaleFactor;
    minimumShadowBlurRadius *= _scaleFactor;
    maximumShadowBlurRadius *= _scaleFactor;
    height *= _scaleFactor;
    iconSize *= _scaleFactor;
    spacing *= _scaleFactor;
}


// **


DesignSystem::FloatingToolBar::~FloatingToolBar() = default;

const QMarginsF& DesignSystem::FloatingToolBar::margins() const
{
    return d->margins;
}

const QMarginsF& DesignSystem::FloatingToolBar::shadowMargins() const
{
    return d->shadowMargins;
}

qreal DesignSystem::FloatingToolBar::minimumShadowBlurRadius() const
{
    return d->minimumShadowBlurRadius;
}

qreal DesignSystem::FloatingToolBar::maximumShadowBlurRadius() const
{
    return d->maximumShadowBlurRadius;
}

qreal DesignSystem::FloatingToolBar::height() const
{
    return d->height;
}

const QSizeF& DesignSystem::FloatingToolBar::iconSize() const
{
    return d->iconSize;
}

qreal DesignSystem::FloatingToolBar::spacing() const
{
    return d->spacing;
}

DesignSystem::FloatingToolBar::FloatingToolBar(qreal _scaleFactor, int _density)
    : d(new Implementation(_scaleFactor, _density))
{
}


// ****


class DesignSystem::Tab::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor, int _density);

    qreal minimumWidth = 90.0;
    qreal heightWithText = 48.0;
    qreal heightWithIcon = 48.0;
    qreal heightWithTextAndIcon = 48.0;
    qreal heightWithTextAndLeadingIcon = 72.0;
    QMarginsF margins = { 24.0, 12.0, 24.0, 12.0 };
    qreal spacing = 12.0;
    QSizeF iconSize = { 24.0, 24.0 };
};

DesignSystem::Tab::Implementation::Implementation(qreal _scaleFactor, int _density)
{
    if (_density > 0) {
        const auto delta = 4.0 * _scaleFactor * _density;
        const auto halfDelta = delta / 2.0;
        heightWithText -= delta;
        heightWithIcon -= delta;
        heightWithTextAndIcon -= delta;
        heightWithTextAndLeadingIcon -= delta;
        margins.setTop(margins.top() - halfDelta);
        margins.setBottom(margins.bottom() - halfDelta);
    }

    minimumWidth *= _scaleFactor;
    heightWithText *= _scaleFactor;
    heightWithIcon *= _scaleFactor;
    heightWithTextAndIcon *= _scaleFactor;
    heightWithTextAndLeadingIcon *= _scaleFactor;
    margins *= _scaleFactor;
    spacing *= _scaleFactor;
    iconSize *= _scaleFactor;
}

// **

DesignSystem::Tab::~Tab() = default;

qreal DesignSystem::Tab::minimumWidth() const
{
    return d->minimumWidth;
}

qreal DesignSystem::Tab::heightWithText() const
{
    return d->heightWithText;
}

qreal DesignSystem::Tab::heightWithIcon() const
{
    return d->heightWithIcon;
}

qreal DesignSystem::Tab::heightWithTextAndIcon() const
{
    return d->heightWithTextAndIcon;
}

qreal DesignSystem::Tab::heightWithTextAndLeadingIcon() const
{
    return d->heightWithTextAndLeadingIcon;
}

QMarginsF DesignSystem::Tab::margins() const
{
    return d->margins;
}

qreal DesignSystem::Tab::spacing() const
{
    return d->spacing;
}

QSizeF DesignSystem::Tab::iconSize() const
{
    return d->iconSize;
}

DesignSystem::Tab::Tab(qreal _scaleFactor, int _density)
    : d(new Implementation(_scaleFactor, _density))
{
}


// ****


class DesignSystem::TabBar::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor);

    qreal scrollableLeftMargin = 52.0;
    qreal underlineHeight = 2.0;
};

DesignSystem::TabBar::Implementation::Implementation(qreal _scaleFactor)
{
    scrollableLeftMargin *= _scaleFactor;
    underlineHeight *= _scaleFactor;
}

// **

DesignSystem::TabBar::~TabBar() = default;

qreal DesignSystem::TabBar::scrollableLeftMargin() const
{
    return d->scrollableLeftMargin;
}

qreal DesignSystem::TabBar::underlineHeight() const
{
    return d->underlineHeight;
}

DesignSystem::TabBar::TabBar(qreal _scaleFactor)
    : d(new Implementation(_scaleFactor))
{
}


// ****


class DesignSystem::Stepper::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor);

    qreal stepHeight = 72.0;
    QMarginsF margins = { 24.0, 24.0, 24.0, 24.0 };
    QSizeF iconSize = { 24.0, 24.0 };
    qreal spacing = 12.0;
    qreal pathSpacing = 8.0;
    qreal pathWidth = 2.0;
};

DesignSystem::Stepper::Implementation::Implementation(qreal _scaleFactor)
{
    stepHeight *= _scaleFactor;
    margins *= _scaleFactor;
    iconSize *= _scaleFactor;
    spacing *= _scaleFactor;
    pathSpacing *= _scaleFactor;
    pathWidth *= _scaleFactor;
}

// **

DesignSystem::Stepper::~Stepper() = default;

qreal DesignSystem::Stepper::height() const
{
    return d->stepHeight;
}

QMarginsF DesignSystem::Stepper::margins() const
{
    return d->margins;
}

QSizeF DesignSystem::Stepper::iconSize() const
{
    return d->iconSize;
}

qreal DesignSystem::Stepper::spacing() const
{
    return d->spacing;
}

qreal DesignSystem::Stepper::pathSpacing() const
{
    return d->pathSpacing;
}

qreal DesignSystem::Stepper::pathWidth() const
{
    return d->pathWidth;
}

DesignSystem::Stepper::Stepper(qreal _scaleFactor)
    : d(new Implementation(_scaleFactor))
{
}


// ****


class DesignSystem::Drawer::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor, int _density, const Color& _color);

    QMarginsF margins = { 16.0, 16.0, 16.0, 16.0 };
    QMarginsF actionMargins = { 16.0, 12.0, 12.0, 12.0 };
    QMarginsF selectionMargins = { 8.0, 4.0, 8.0, 4.0 };
    qreal spacing = 32.0;
    qreal width = 304.0;
    qreal actionHeight = 48.0;
    QSizeF iconSize = { 24.0, 24.0 };
    qreal separatorHeight = 0.5;
    qreal separatorSpacing = 8.0;
    QColor selectionColor;
};

DesignSystem::Drawer::Implementation::Implementation(qreal _scaleFactor, int _density,
                                                     const Color& _color)
{
    if (_density > 0) {
        const auto delta = 4.0 * _scaleFactor * _density;
        const auto halfDelta = delta / 2.0;
        margins.setTop(margins.top() - halfDelta);
        margins.setBottom(margins.bottom() - halfDelta);
        actionMargins.setTop(actionMargins.top() - halfDelta);
        actionMargins.setBottom(actionMargins.bottom() - halfDelta);
        spacing -= halfDelta;
        actionHeight -= delta;
        separatorSpacing -= halfDelta;
    }

    margins *= _scaleFactor;
    actionMargins *= _scaleFactor;
    selectionMargins *= _scaleFactor;
    spacing *= _scaleFactor;
    width *= _scaleFactor;
    actionHeight *= _scaleFactor;
    iconSize *= _scaleFactor;
    separatorHeight *= _scaleFactor;
    separatorSpacing *= _scaleFactor;
    selectionColor = _color.accent();
    selectionColor.setAlphaF(0.14);
}

// **

DesignSystem::Drawer::~Drawer() = default;

QMarginsF DesignSystem::Drawer::margins() const
{
    return d->margins;
}

QMarginsF DesignSystem::Drawer::actionMargins() const
{
    return d->actionMargins;
}

QMarginsF DesignSystem::Drawer::selectionMargins() const
{
    return d->selectionMargins;
}

qreal DesignSystem::Drawer::spacing() const
{
    return d->spacing;
}

qreal DesignSystem::Drawer::width() const
{
    return d->width;
}

qreal DesignSystem::Drawer::actionHeight() const
{
    return d->actionHeight;
}

QSizeF DesignSystem::Drawer::iconSize() const
{
    return d->iconSize;
}

qreal DesignSystem::Drawer::separatorHeight() const
{
    return d->separatorHeight;
}

qreal DesignSystem::Drawer::separatorSpacing() const
{
    return d->separatorSpacing;
}

QColor DesignSystem::Drawer::selectionColor() const
{
    return d->selectionColor;
}

DesignSystem::Drawer::Drawer(qreal _scaleFactor, int _density, const Color& _color)
    : d(new Implementation(_scaleFactor, _density, _color))
{
}


// ****


class DesignSystem::TreeOneLineItem::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor, int _density);

    QMarginsF margins = { 16.0, 16.0, 16.0, 16.0 };
    qreal height = 56.0;
    qreal contentHeight = 0.0;
    qreal spacing = 8.0;
    QSizeF iconSize = { 32.0, 32.0 };
    QSizeF avatarSize = { 40.0, 40.0 };
};

DesignSystem::TreeOneLineItem::Implementation::Implementation(qreal _scaleFactor, int _density)
{
    if (_density > 0) {
        const auto delta = 4.0 * _scaleFactor * _density;
        const auto halfDelta = delta / 2.0;
        margins.setTop(margins.top() - halfDelta);
        margins.setBottom(margins.bottom() - halfDelta);
        height -= delta;
    }

    margins *= _scaleFactor;
    height *= _scaleFactor;
    spacing *= _scaleFactor;
    iconSize *= _scaleFactor;
    avatarSize *= _scaleFactor;

    contentHeight = height - margins.top() - margins.bottom();
}


// **


DesignSystem::TreeOneLineItem::~TreeOneLineItem() = default;

const QMarginsF& DesignSystem::TreeOneLineItem::margins() const
{
    return d->margins;
}

qreal DesignSystem::TreeOneLineItem::height() const
{
    return d->height;
}

qreal DesignSystem::TreeOneLineItem::contentHeight() const
{
    return d->contentHeight;
}

qreal DesignSystem::TreeOneLineItem::spacing() const
{
    return d->spacing;
}

const QSizeF& DesignSystem::TreeOneLineItem::iconSize() const
{
    return d->iconSize;
}

const QSizeF& DesignSystem::TreeOneLineItem::avatarSize() const
{
    return d->avatarSize;
}

DesignSystem::TreeOneLineItem::TreeOneLineItem(qreal _scaleFactor, int _density)
    : d(new Implementation(_scaleFactor, _density))
{
}


// ****


class DesignSystem::Tree::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor, const Color& _color);

    QMarginsF margins = { 0.0, 24.0, 0.0, 24.0 };
    qreal indicatorWidth = 40.0;
    qreal arrowHeight = 5.0;
    qreal arrowHalfWidth = 4.0;
    QColor selectionColor;
};

DesignSystem::Tree::Implementation::Implementation(qreal _scaleFactor, const Color& _color)
{
    margins *= _scaleFactor;
    indicatorWidth *= _scaleFactor;
    arrowHeight *= _scaleFactor;
    arrowHalfWidth *= _scaleFactor;
    selectionColor = _color.accent();
    selectionColor.setAlphaF(0.14);
}

// **

DesignSystem::Tree::~Tree() = default;

const QMarginsF& DesignSystem::Tree::margins() const
{
    return d->margins;
}

qreal DesignSystem::Tree::indicatorWidth() const
{
    return d->indicatorWidth;
}

qreal DesignSystem::Tree::arrowHeight() const
{
    return d->arrowHeight;
}

qreal DesignSystem::Tree::arrowHalfWidth() const
{
    return d->arrowHalfWidth;
}

QColor DesignSystem::Tree::selectionColor() const
{
    return d->selectionColor;
}

DesignSystem::Tree::Tree(qreal _scaleFactor, const Color& _color)
    : d(new Implementation(_scaleFactor, _color))
{
}


// ****


class DesignSystem::Card::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor);

    qreal borderRadius = 4.0;
    QMarginsF shadowMargins = { 14.0, 14.0, 14.0, 14.0 };
    qreal minimumShadowBlurRadius = 4.0;
    qreal maximumShadowBlurRadius = 28.0;
};

DesignSystem::Card::Implementation::Implementation(qreal _scaleFactor)
{
    borderRadius *= _scaleFactor;
    shadowMargins *= _scaleFactor;
    minimumShadowBlurRadius *= _scaleFactor;
    maximumShadowBlurRadius *= _scaleFactor;
}


// **


DesignSystem::Card::~Card() = default;

qreal DesignSystem::Card::borderRadius() const
{
    return d->borderRadius;
}

const QMarginsF& DesignSystem::Card::shadowMargins() const
{
    return d->shadowMargins;
}

qreal DesignSystem::Card::minimumShadowBlurRadius() const
{
    return d->minimumShadowBlurRadius;
}

qreal DesignSystem::Card::maximumShadowBlurRadius() const
{
    return d->maximumShadowBlurRadius;
}

DesignSystem::Card::Card(qreal _scaleFactor)
    : d(new Implementation(_scaleFactor))
{
}


// ****


class DesignSystem::Dialog::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor);

    QMarginsF margins = { 24.0, 24.0, 24.0, 12.0 };
    qreal minimumWidth = 420.0;
    qreal normalWidth = 600.0;
    qreal maximumWidth = 800.0;
};

DesignSystem::Dialog::Implementation::Implementation(qreal _scaleFactor)
{
    margins *= _scaleFactor;
    minimumWidth *= _scaleFactor;
    normalWidth *= _scaleFactor;
    maximumWidth *= _scaleFactor;
}

// **

DesignSystem::Dialog::~Dialog() = default;

const QMarginsF& DesignSystem::Dialog::margins() const
{
    return d->margins;
}

qreal DesignSystem::Dialog::minimumWidth() const
{
    return d->minimumWidth;
}

qreal DesignSystem::Dialog::normalWidth() const
{
    return d->normalWidth;
}

qreal DesignSystem::Dialog::maximumWidth() const
{
    return d->maximumWidth;
}

DesignSystem::Dialog::Dialog(qreal _scaleFactor)
    : d(new Implementation(_scaleFactor))
{
}


// ****

class DesignSystem::TaskBar::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor);

    QMarginsF margins = { 24, 24, 24, 24 };
    qreal minimumWidth = 260;
    qreal maximumWidth = 480;
    qreal spacing = 4;
};

DesignSystem::TaskBar::Implementation::Implementation(qreal _scaleFactor)
{
    margins *= _scaleFactor;
    minimumWidth *= _scaleFactor;
    maximumWidth *= _scaleFactor;
    spacing *= _scaleFactor;
}


// **


DesignSystem::TaskBar::~TaskBar() = default;

const QMarginsF& DesignSystem::TaskBar::margins() const
{
    return d->margins;
}

qreal DesignSystem::TaskBar::minimumWidth() const
{
    return d->minimumWidth;
}

qreal DesignSystem::TaskBar::maximumWidth() const
{
    return d->maximumWidth;
}

qreal DesignSystem::TaskBar::spacing() const
{
    return d->spacing;
}

DesignSystem::TaskBar::TaskBar(qreal _scaleFactor)
    : d(new Implementation(_scaleFactor))
{
}


// ****

class DesignSystem::ProjectCard::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor);

    QSizeF size = { 400, 230 };
    QMarginsF margins = { 24, 72, 24, 24 };
    qreal spacing = 10;
};

DesignSystem::ProjectCard::Implementation::Implementation(qreal _scaleFactor)
{
    size *= _scaleFactor;
    margins *= _scaleFactor;
    spacing *= _scaleFactor;
}


// **


DesignSystem::ProjectCard::~ProjectCard() = default;

const QSizeF& DesignSystem::ProjectCard::size() const
{
    return d->size;
}

const QMarginsF& DesignSystem::ProjectCard::margins() const
{
    return d->margins;
}

qreal DesignSystem::ProjectCard::spacing() const
{
    return d->spacing;
}

DesignSystem::ProjectCard::ProjectCard(qreal _scaleFactor)
    : d(new Implementation(_scaleFactor))
{
}


// ****


class DesignSystem::CharacterCard::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor);

    QSizeF primarySize = { 174, 242 };
    QSizeF secondarySize = { 154, 162 };
    QSizeF tertiarySize = { 154, 128 };
    QSizeF undefinedSize = { 154, 46 };
    qreal spacing = 12.0;
};

DesignSystem::CharacterCard::Implementation::Implementation(qreal _scaleFactor)
{
    primarySize *= _scaleFactor;
    secondarySize *= _scaleFactor;
    tertiarySize *= _scaleFactor;
    undefinedSize *= _scaleFactor;
    spacing *= _scaleFactor;
}


// **


DesignSystem::CharacterCard::~CharacterCard() = default;

const QSizeF& DesignSystem::CharacterCard::primarySize() const
{
    return d->primarySize;
}

const QSizeF& DesignSystem::CharacterCard::secondarySize() const
{
    return d->secondarySize;
}

const QSizeF& DesignSystem::CharacterCard::tertiarySize() const
{
    return d->tertiarySize;
}

const QSizeF& DesignSystem::CharacterCard::undefinedSize() const
{
    return d->undefinedSize;
}

qreal DesignSystem::CharacterCard::spacing() const
{
    return d->spacing;
}

DesignSystem::CharacterCard::CharacterCard(qreal _scaleFactor)
    : d(new Implementation(_scaleFactor))
{
}


// ****


class DesignSystem::LocationCard::Implementation
{
public:
    explicit Implementation(qreal _scaleFactor);

    QSizeF primarySize = { 174, 242 };
    QSizeF secondarySize = { 154, 162 };
    QSizeF tertiarySize = { 154, 128 };
    QSizeF undefinedSize = { 154, 46 };
    qreal spacing = 12.0;
};

DesignSystem::LocationCard::Implementation::Implementation(qreal _scaleFactor)
{
    primarySize *= _scaleFactor;
    secondarySize *= _scaleFactor;
    tertiarySize *= _scaleFactor;
    undefinedSize *= _scaleFactor;
    spacing *= _scaleFactor;
}


// **


DesignSystem::LocationCard::~LocationCard() = default;

const QSizeF& DesignSystem::LocationCard::primarySize() const
{
    return d->primarySize;
}

const QSizeF& DesignSystem::LocationCard::secondarySize() const
{
    return d->secondarySize;
}

const QSizeF& DesignSystem::LocationCard::tertiarySize() const
{
    return d->tertiarySize;
}

const QSizeF& DesignSystem::LocationCard::undefinedSize() const
{
    return d->undefinedSize;
}

qreal DesignSystem::LocationCard::spacing() const
{
    return d->spacing;
}

DesignSystem::LocationCard::LocationCard(qreal _scaleFactor)
    : d(new Implementation(_scaleFactor))
{
}


// ****


class DesignSystemPrivate
{
public:
    explicit DesignSystemPrivate(ApplicationTheme _theme = ApplicationTheme::DarkAndLight,
                                 qreal _scaleFactor = 1.0, int _density = false,
                                 const DesignSystem::Color& _color = {});

    ApplicationTheme theme = ApplicationTheme::DarkAndLight;
    qreal scaleFactor = 1.0;
    int density = 0;

    QMarginsF pageMargins = { 16.0, 26.0, 16.0, 16.0 };
    qreal pageSpacing = 16.0;
    qreal inactiveTextOpacity = 0.68;
    qreal inactiveItemOpacity = 0.4;
    qreal disabledTextOpacity = 0.46;
    qreal hoverBackgroundOpacity = 0.12;
    qreal focusBackgroundOpacity = 0.20;
    qreal elevationStartOpacity = 0.04;
    qreal elevationEndOpacity = 0.08;

    DesignSystem::Color color;
    DesignSystem::Font font;
    DesignSystem::Layout layout;
    DesignSystem::Layout compactLayout;
    DesignSystem::AppBar appBar;
    DesignSystem::ContextMenu contextMenu;
    DesignSystem::Label label;
    DesignSystem::Button button;
    DesignSystem::IconButton iconButton;
    DesignSystem::RadioButton radioButton;
    DesignSystem::CheckBox checkBox;
    DesignSystem::Toggle toggle;
    DesignSystem::Slider slider;
    DesignSystem::ProgressBar progressBar;
    DesignSystem::TextField textField;
    DesignSystem::ScrollBar scrollBar;
    DesignSystem::FloatingToolBar floatingToolBar;
    DesignSystem::Tab tab;
    DesignSystem::TabBar tabBar;
    DesignSystem::Stepper stepper;
    DesignSystem::Drawer drawer;
    DesignSystem::TreeOneLineItem treeOneLineItem;
    DesignSystem::Tree tree;
    DesignSystem::Card card;
    DesignSystem::Dialog dialog;
    DesignSystem::TaskBar taskBar;
    DesignSystem::ProjectCard projectCard;
    DesignSystem::CharacterCard characterCard;
    DesignSystem::LocationCard locationCard;
};

DesignSystemPrivate::DesignSystemPrivate(ApplicationTheme _theme, qreal _scaleFactor, int _density,
                                         const DesignSystem::Color& _color)
    : theme(_theme)
    , scaleFactor(_scaleFactor)
    , density(_density)
    , color(_color)
    , font(_scaleFactor)
    , layout(_scaleFactor)
    , compactLayout(_scaleFactor, _density)
    , appBar(_scaleFactor, _density)
    , contextMenu(_scaleFactor)
    , label(_scaleFactor, _density)
    // для кнопок делаем увеличенный размер для большей гармоничности
    , button(_scaleFactor, _density > 0 ? _density - 1 : _density)
    , iconButton(_scaleFactor, _density)
    , radioButton(_scaleFactor, _density)
    , checkBox(_scaleFactor, _density)
    , toggle(_scaleFactor)
    , slider(_scaleFactor, _density)
    , progressBar(_scaleFactor)
    , textField(_scaleFactor, _density)
    , scrollBar(_scaleFactor, _color)
    , floatingToolBar(_scaleFactor, _density)
    , tab(_scaleFactor, _density)
    , tabBar(_scaleFactor)
    , stepper(_scaleFactor)
    , drawer(_scaleFactor, _density, _color)
    // для элементов списков делаем уменьшенный размер для большей гармоничности
    // NOTE: Это аффектит на редакторы текстовые поля в делегатах, там выглядит очень уёбищно
    , treeOneLineItem(_scaleFactor, _density > 0 ? _density + 1 : _density)
    , tree(_scaleFactor, _color)
    , card(_scaleFactor)
    , dialog(_scaleFactor)
    , taskBar(_scaleFactor)
    , projectCard(_scaleFactor)
    , characterCard(_scaleFactor)
    , locationCard(_scaleFactor)
{
    pageMargins *= _scaleFactor;
    pageSpacing *= _scaleFactor;
}

// **

ApplicationTheme DesignSystem::theme()
{
    return instance()->d->theme;
}

void DesignSystem::updateLanguage()
{
    //
    // Просто пересоздаём инстанс со стилями, а шрифты подхватятся при создании объекта Font
    //
    instance()->d.reset(new DesignSystemPrivate(theme(), scaleFactor(), density(), color()));
}

void DesignSystem::setTheme(ApplicationTheme _theme)
{
    if (instance()->d->theme == _theme) {
        return;
    }

    instance()->d->theme = _theme;

    setColor(color(_theme));
}

qreal DesignSystem::scaleFactor()
{
    return instance()->d->scaleFactor;
}

void DesignSystem::setScaleFactor(qreal _scaleFactor)
{
    if (qFuzzyCompare(instance()->d->scaleFactor, _scaleFactor)) {
        return;
    }

    instance()->d.reset(new DesignSystemPrivate(theme(), _scaleFactor, density(), color()));
}

int DesignSystem::density()
{
    return instance()->d->density;
}

void DesignSystem::setDensity(int _density)
{
    Q_ASSERT(0 <= _density && _density < 4);

    if (instance()->d->density == _density) {
        return;
    }

    instance()->d.reset(new DesignSystemPrivate(theme(), scaleFactor(), _density, color()));
}

QMarginsF DesignSystem::pageMargins()
{
    return instance()->d->pageMargins;
}

qreal DesignSystem::pageSpacing()
{
    return instance()->d->pageSpacing;
}

qreal DesignSystem::inactiveTextOpacity()
{
    return instance()->d->inactiveTextOpacity;
}

qreal DesignSystem::inactiveItemOpacity()
{
    return instance()->d->inactiveItemOpacity;
}

qreal DesignSystem::disabledTextOpacity()
{
    return instance()->d->disabledTextOpacity;
}

qreal DesignSystem::hoverBackgroundOpacity()
{
    return instance()->d->hoverBackgroundOpacity;
}

qreal DesignSystem::focusBackgroundOpacity()
{
    return instance()->d->focusBackgroundOpacity;
}

qreal DesignSystem::elevationStartOpacity()
{
    return instance()->d->elevationStartOpacity;
}

qreal DesignSystem::elevationEndOpacity()
{
    return instance()->d->elevationEndOpacity;
}

const DesignSystem::Color& DesignSystem::color()
{
    return instance()->d->color;
}

DesignSystem::Color DesignSystem::color(ApplicationTheme _forTheme)
{
    QColor primary;
    QColor onShadow;
    QColor accent;
    QColor background;
    QColor surface;
    QColor error;
    QColor shadow;
    QColor onPrimary;
    QColor onAccent;
    QColor onBackground;
    QColor onSurface;
    QColor onError;

    switch (_forTheme) {
    case Ui::ApplicationTheme::DarkAndLight: {
        primary = "#323740";
        accent = "#448aff";
        background = "#ffffff";
        surface = "#f3f3f3";
        error = "#ec3740";
        shadow = [] {
            QColor color = "#000000";
            color.setAlphaF(0.36);
            return color;
        }();
        onPrimary = "#ffffff";
        onAccent = "#ffffff";
        onBackground = "#000000";
        onSurface = "#000000";
        onError = "#ffffff";
        onShadow = "#ffffff";
        break;
    }

    case Ui::ApplicationTheme::Dark: {
        primary = "#323740";
        accent = "#5796ff";
        background = "#272b34";
        surface = "#22262e";
        error = "#ff4e4e";
        shadow = [] {
            QColor color = "#000000";
            color.setAlphaF(0.68);
            return color;
        }();
        onPrimary = "#ffffff";
        onAccent = "#f8f8f2";
        onBackground = "#f8f8f2";
        onSurface = "#f8f8f2";
        onError = "#f8f8f2";
        onShadow = "#f8f8f2";
        break;
    }

    case Ui::ApplicationTheme::Light: {
        primary = "#e4e4e4";
        accent = "#448aff";
        background = "#ffffff";
        surface = "#f3f3f3";
        error = "#ec3740";
        shadow = [] {
            QColor color = "#000000";
            color.setAlphaF(0.36);
            return color;
        }();
        onPrimary = "#38393a";
        onAccent = "#ffffff";
        onBackground = "#000000";
        onSurface = "#000000";
        onError = "#ffffff";
        onShadow = "#FFFFFF";
        break;
    }

    case Ui::ApplicationTheme::Custom: {
        //
        // Кастомная палитра берётся из параметров приложения
        //
        break;
    }
    }

    auto newColor(instance()->d->color);
    newColor.setPrimary(primary);
    newColor.setAccent(accent);
    newColor.setBackground(background);
    newColor.setSurface(surface);
    newColor.setError(error);
    newColor.setShadow(shadow);
    newColor.setOnPrimary(onPrimary);
    newColor.setOnAccent(onAccent);
    newColor.setOnBackground(onBackground);
    newColor.setOnSurface(onSurface);
    newColor.setOnError(onError);
    newColor.setOnShadow(onShadow);
    newColor.setTextEditor(background);
    newColor.setOnTextEditor(onBackground);
    return newColor;
}

void DesignSystem::setColor(const DesignSystem::Color& _color)
{
    instance()->d.reset(new DesignSystemPrivate(theme(), scaleFactor(), density(), _color));
}

const DesignSystem::Font& DesignSystem::font()
{
    return instance()->d->font;
}

const DesignSystem::Layout& DesignSystem::layout()
{
    return instance()->d->layout;
}

const DesignSystem::Layout& DesignSystem::compactLayout()
{
    return instance()->d->compactLayout;
}

const DesignSystem::AppBar& DesignSystem::appBar()
{
    return instance()->d->appBar;
}

const DesignSystem::ContextMenu& DesignSystem::contextMenu()
{
    return instance()->d->contextMenu;
}

const DesignSystem::Label& DesignSystem::label()
{
    return instance()->d->label;
}

const DesignSystem::Button& DesignSystem::button()
{
    return instance()->d->button;
}

const DesignSystem::IconButton& DesignSystem::iconButton()
{
    return instance()->d->iconButton;
}

const DesignSystem::RadioButton& DesignSystem::radioButton()
{
    return instance()->d->radioButton;
}

const DesignSystem::CheckBox& DesignSystem::checkBox()
{
    return instance()->d->checkBox;
}

const DesignSystem::Toggle& DesignSystem::toggle()
{
    return instance()->d->toggle;
}

const DesignSystem::Slider& DesignSystem::slider()
{
    return instance()->d->slider;
}

const DesignSystem::ProgressBar& DesignSystem::progressBar()
{
    return instance()->d->progressBar;
}

const DesignSystem::TextField& DesignSystem::textField()
{
    return instance()->d->textField;
}

const DesignSystem::ScrollBar& DesignSystem::scrollBar()
{
    return instance()->d->scrollBar;
}

const DesignSystem::FloatingToolBar& DesignSystem::floatingToolBar()
{
    return instance()->d->floatingToolBar;
}

const DesignSystem::Tab& DesignSystem::tab()
{
    return instance()->d->tab;
}

const DesignSystem::TabBar& DesignSystem::tabBar()
{
    return instance()->d->tabBar;
}

const DesignSystem::Stepper& DesignSystem::stepper()
{
    return instance()->d->stepper;
}

const DesignSystem::Drawer& DesignSystem::drawer()
{
    return instance()->d->drawer;
}

const DesignSystem::TreeOneLineItem& DesignSystem::treeOneLineItem()
{
    return instance()->d->treeOneLineItem;
}

const DesignSystem::Tree& DesignSystem::tree()
{
    return instance()->d->tree;
}

const DesignSystem::Card& DesignSystem::card()
{
    return instance()->d->card;
}

const DesignSystem::Dialog& DesignSystem::dialog()
{
    return instance()->d->dialog;
}

const DesignSystem::TaskBar& DesignSystem::taskBar()
{
    return instance()->d->taskBar;
}

const DesignSystem::ProjectCard& DesignSystem::projectCard()
{
    return instance()->d->projectCard;
}

const DesignSystem::CharacterCard& DesignSystem::characterCard()
{
    return instance()->d->characterCard;
}

const DesignSystem::LocationCard& DesignSystem::locationCard()
{
    return instance()->d->locationCard;
}

DesignSystem::~DesignSystem() = default;

DesignSystem::DesignSystem()
    : d(new DesignSystemPrivate)
{
}

DesignSystem* DesignSystem::instance()
{
    static DesignSystem* s_designSystem = nullptr;
    if (s_designSystem == nullptr) {
        //
        // Шрифты должны быть добавлены до того, как будет инициилизирована дизайн система
        //
        const auto fontFamilies = QFontDatabase().families();
        Q_ASSERT(fontFamilies.contains("Roboto"));
        Q_ASSERT(fontFamilies.contains("Material Design Icons"));
        Q_ASSERT(fontFamilies.contains("Font Awesome 6 Brands"));

        s_designSystem = new DesignSystem;
    }
    return s_designSystem;
}

} // namespace Ui
