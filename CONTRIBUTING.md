# Contributing / Contribuer

🇬🇧 [English](#english) · 🇫🇷 [Français](#français)

## English

Thanks for helping! Issues and pull requests can be written in English or French.

**Hardware reports are very valuable.** If you flashed a bridge, open an issue with the
"Hardware report" template: brand and model, frequency band, Ethernet PHY if known, and
whether it works.

**Before opening a pull request**
1. Keep the radio stack untouched: changes to the Taixin SDK go through
   `patches/sdk-webcfg.patch` and must stay minimal.
2. Watch the memory budget: the build prints `bridge SKB pool`. A change that lowers it
   by more than a few KB must say why. The build fails below 48 KB.
3. Run the host tests (see the "Tests" section of the README). New API endpoints need tests.
4. Every text shown in the interface must exist in French and English (`EN` table in
   `www/index.html`; French is the source text).
5. Regenerate the embedded page if you changed `www/index.html`:
   `python3 tools/embed_www.py www/index.html webcfg/webcfg_www.c`.
6. Add a line to `CHANGELOG.md` (English and French).

**Code style**: C99 with GNU extensions, 4 spaces, no dynamic allocation outside lwIP,
everything in the webcfg task (lwIP runs with `NO_SYS=1`).

## Français

Merci pour votre aide ! Les tickets et les *pull requests* peuvent être rédigés en français ou en anglais.

**Les retours sur le matériel sont précieux.** Si vous avez flashé un pont, ouvrez un ticket
avec le modèle « Hardware report » : marque et modèle, bande de fréquences, PHY Ethernet
si vous le connaissez, et si cela fonctionne.

**Avant d'ouvrir une *pull request***
1. Ne touchez pas à la pile radio : les modifications du SDK Taixin passent par
   `patches/sdk-webcfg.patch` et doivent rester minimales.
2. Surveillez le budget mémoire : la compilation affiche `bridge SKB pool`. Une modification
   qui le réduit de plus de quelques Ko doit être justifiée. La compilation échoue sous 48 Ko.
3. Lancez les tests sur PC (section « Tests » du README). Un nouveau point d'entrée de l'API doit être testé.
4. Tout texte affiché dans l'interface doit exister en français et en anglais (table `EN`
   de `www/index.html` ; le français est le texte source).
5. Régénérez la page embarquée si vous avez modifié `www/index.html` :
   `python3 tools/embed_www.py www/index.html webcfg/webcfg_www.c`.
6. Ajoutez une ligne au `CHANGELOG.md` (en anglais et en français).

**Style de code** : C99 avec extensions GNU, 4 espaces, pas d'allocation dynamique hors de
lwIP, tout dans la tâche webcfg (lwIP tourne en `NO_SYS=1`).
