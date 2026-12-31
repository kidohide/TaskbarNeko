#pragma once

#include <windows.h>

namespace cat {
enum class CatColor : DWORD { black = 0, white = 1 };

enum MenuCommand : UINT { chooseBlack = 1, chooseWhite, quitWidget, aboutWidget, toggleStartup };

inline const wchar_t* aboutTitle(LANGID language) {
    return PRIMARYLANGID(language) == LANG_JAPANESE
        ? L"このプログラムについて" : L"About TaskbarNeko";
}

inline HMENU createCatMenu(CatColor color, LANGID language = GetUserDefaultUILanguage(),
                           bool startWithWindows = false) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return nullptr;
    const bool japanese = PRIMARYLANGID(language) == LANG_JAPANESE;
    AppendMenuW(menu, MF_STRING, chooseBlack, japanese ? L"黒猫" : L"Black Cat");
    AppendMenuW(menu, MF_STRING, chooseWhite, japanese ? L"白猫" : L"White Cat");
    CheckMenuRadioItem(menu, chooseBlack, chooseWhite,
                       color == CatColor::white ? chooseWhite : chooseBlack, MF_BYCOMMAND);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (startWithWindows ? MF_CHECKED : MF_UNCHECKED), toggleStartup,
                japanese ? L"Windows起動時に自動起動" : L"Start with Windows");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, aboutWidget, aboutTitle(language));
    AppendMenuW(menu, MF_STRING, quitWidget, japanese ? L"TaskbarNeko を終了" : L"Exit TaskbarNeko");
    return menu;
}
} // namespace cat
