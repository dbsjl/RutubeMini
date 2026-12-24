#include "localization.hpp"
#include "button_icons.hpp"

namespace pspapp {
const char* text(TextId id, Locale locale) {
    const auto index = static_cast<std::size_t>(id);
    if (locale == Locale::EnUs) return kTranslationsEnUs[index];
    if (locale == Locale::RuRu) return kTranslationsRuRu[index];
    return kTranslationsZhHans[index];
}

std::string formatText(TextId id, Locale locale, std::initializer_list<TextArg> args) {
    std::string result = text(id, locale);
    for (const auto& arg : args) {
        const std::string token = "{" + std::string(arg.name) + "}";
        size_t position = 0;
        while ((position = result.find(token, position)) != std::string::npos) {
            result.replace(position, token.size(), arg.value);
            position += arg.value.size();
        }
    }
    return result;
}

const char* buttonGlyph(ControllerButton button) {
    return button == ControllerButton::Circle ? BTN_CIRCLE : BTN_CROSS;
}

const char* localeCode(Locale locale) {
    if (locale == Locale::EnUs) return "en-US";
    if (locale == Locale::RuRu) return "ru-RU";
    return "zh-Hans";
}
} // namespace pspapp
