The grayscale UI atlases in `../menu-font-{10,14,18}.a8` use Sarasa Gothic SC SemiBold (更纱黑体 SC, `Sarasa-SemiBold.ttc`, face 1), copyright 2015–2025 Renzhi Li and contributors, under SIL OFL 1.1. See [Sarasa-OFL.txt](Sarasa-OFL.txt).

Regenerate the atlases with `../../tools/generate_menu_font.py`. Each size uses one baseline for Chinese characters, Latin letters and digits. The generator samples the 10-pixel atlas at 4× and averages coverage into each output pixel so tall strokes fit their cells. The game loads one atlas at startup according to viewport size and density.
