# Авторы и благодарности

- «Смута: Ожившие мертвецы» — Александр Иванович Разбаков
  и Андрей Иванович Разбаков, группа Gelios.
- Raising Dead («Смута 2») — Gelios Software.
- Smutabor Patch и новый SDL2-порт — RetrogamingNaBalkone.
- Old-Games.RU и сообщество — сохранение игр и публикация исправлений.
- oFF_rus и reg2s — smuta_xp_fix; MisterGrim — участие в исправлениях «Смуты».

Атрибуция оригинальных игр и исправлений основана на `README_MODERN.TXT`
локальных комплектов; она не означает включения этих материалов в порт.
Сведения будут уточняться по мере исследований.

[MIT](LICENSE) относится к новому коду проекта. Оригинальные игры и сторонние
материалы сохраняют права и условия своих правообладателей.

Музыкальные декодеры miniaudio (David Reid) и stb_vorbis (Sean Barrett и соавторы) взяты из локального проекта Smutabor с указанными там ревизиями и SHA-256. Распространяются с исходными лицензиями. [Ревизии и происхождение](third_party/audio/music.lock.json), [лицензия miniaudio](third_party/audio/LICENSE.miniaudio), [лицензия stb](third_party/audio/LICENSE.stb).

Запись PNG использует [stb_image_write 1.19](third_party/stb_image_write.md) под лицензией MIT.

## Шрифты меню

- «Смута» — [Ruslan Display](https://github.com/google/fonts/tree/main/ofl/ruslandisplay), Copyright 2011 Oleg Snarsky, Denis Masharov, Vladimir Rabdu. [SIL OFL 1.1](third_party/menu/RuslanDisplay-OFL.txt).
- Raising Dead — [Rubik](https://github.com/google/fonts/tree/main/ofl/rubik), Copyright 2015 The Rubik Project Authors. [SIL OFL 1.1](third_party/menu/Rubik-OFL.txt).

Для меню используются растровые наборы знаков [glyphs.inc](third_party/menu/glyphs.inc), на которые распространяются лицензии шрифтов. Чтобы их воспроизвести, поместите RuslanDisplay-Regular.ttf и Rubik[wght].ttf в соответствующие папки `ruslandisplay` и `rubik` под `build/windows/menu-fonts` и выполните `py tools/menu-fonts.py build/windows/menu-fonts` с Pillow 13.0.0. [Скрипт](tools/menu-fonts.py) проверяет SHA-256 исходных TTF. Установка шрифтов для игры не требуется.
