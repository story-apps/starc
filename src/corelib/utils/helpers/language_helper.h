#pragma once

#include <corelib_global.h>

class QLocale;


class CORE_LIBRARY_EXPORT LanguageHelper
{
public:
    /**
     * @brief Для португальского различаем Португалию и Бразилию а для остальных языков, как и
     *        раньше, используем регион по умолчанию
     */
    static QLocale applicationLocale(const QLocale& _locale);

    /**
     * @brief Преобразовать значения языка из перечисления Qt6 в Qt5
     */
    static int qt6LanguageIdToQt5Id(int _qt6Id);

    /**
     * @brief Преобразовать значения языка из перечисления Qt5 в Qt6
     */
    static int qt5LanguageIdToQt6Id(int _qt5Id);
};
