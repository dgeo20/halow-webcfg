# HaLow WebCfg

**Une interface web autonome pour les ponts Ethernet Wi‑Fi HaLow (802.11ah) à base de Taixin TXW8301.**

[🇬🇧 English](README.md) · 🇫🇷 Français

Les ponts HaLow à bas prix construits sur le Taixin TXW8301 (Anjielo et boîtiers
similaires) sont livrés avec un firmware qui ne se règle que par commandes AT ou par un
bouton d'appairage. HaLow WebCfg garde **la pile radio Taixin d'origine, sans la modifier**,
et ajoute **sur chaque nœud** une interface web comparable à celle d'un point d'accès
Wi‑Fi : sans serveur, sans application, sans cloud.

![Tableau de bord](docs/images/dashboard-fr.png)

| Outils : ping, traceroute, scan, bruit | Réglages radio |
|---|---|
| ![Outils](docs/images/tools-fr.png) | ![Radio](docs/images/radio-fr.png) |

> Captures de la version 1.2.6 sur le banc de test Linux (radio simulée, valeurs réalistes).
> L'interface passe du français à l'anglais en un clic.

---

## Fonctions

**Configuration**
- Rôle (point d'accès, station, répéteur, membre de groupe), SSID, clé WPA‑PSK, SSID masqué,
  isolation des clients, itinérance, appairage.
- Liste de canaux ou plage continue, largeur 1/2/4/8 MHz, canal primaire, ACS,
  puissance, MCS, agrégation des trames, beacon, DTIM, heartbeat, délai d'inactivité, délai ACK supplémentaire
  pour les longues liaisons (calculé depuis la distance).
- Réglages multicast pour l'IPTV et la vidéo (MCS, largeur, copies, attente de canal libre,
  conversion en unicast).
- Gestion des stations : déconnecter, désappairer, liste blanche « appairées seulement ».
- **Configuration de groupe** : SSID, clé, fréquences, largeur et puissance envoyés à plusieurs nœuds d'un coup.
- Adresse d'administration propre à chaque nœud : DHCP avec adresse de secours automatique,
  ou statique. Serveur DNS optionnel.

**Supervision**
- Tableau de bord : jauge de signal, stations, trafic radio, température, RAM ; topologie des liaisons.
- Historique sur 15 minutes : RSSI, EVM, trames/s, température de la puce.
- Par station : débit radio (MCS, largeur, débit physique), SNR, durée de connexion.
- Occupation de la RAM : tas système et file de paquets du pont (valeur actuelle et pic).
- Découverte des nœuds : tous les ponts équipés de WebCfg sont listés, par le câble et par la radio.

**Outils**
- Mode **pointage d'antenne** plein écran (rafraîchi toutes les 0,5 s, meilleure valeur, bip optionnel).
- **Scan de site** (rôle Station) et **bruit de fond par canal**.
- **Ping et traceroute** depuis le pont lui‑même, par adresse IP ou par nom.

**Robustesse**
- Compatible avec les ponts Taixin d'origine : la pile radio n'est pas touchée.
- Mot de passe (HTTP Basic, empreinte SHA‑256 salée), protection CSRF, frein contre les tentatives en rafale.
- Mode sans échec : si le module web ne tient pas 30 s sur 3 démarrages de suite, il reste
  coupé au démarrage suivant. Le pont et la mise à jour OTA restent toujours disponibles.
- Interface en français ou en anglais, choix mémorisé par le navigateur.

---

## Matériel pris en charge

| Appareil | État |
|---|---|
| Pont HaLow Anjielo, TXW8301, 868 MHz | ✅ testé |
| Autres ponts TXW8301 construits sur la conception de référence Taixin | devrait fonctionner, non testé |

Le firmware s'appuie sur les PHY Ethernet détectés automatiquement par le SDK Taixin
(IP101G, RTL8201F, SZ18201). Une carte avec un autre PHY perdrait son Ethernet.
**Flashez d'abord un seul pont**, et gardez une sonde CKLink sous la main en secours
(une Blue Pill STM32F103**C8** convient et coûte quelques euros).

---

## Démarrage rapide

### 1. Obtenir le firmware

**Option A : compiler sur GitHub (rien à installer)**
1. Faites un *fork* de ce dépôt.
2. Ouvrez **Actions**, activez les workflows, puis **build → Run workflow**.
3. Au bout d'une minute environ, téléchargez l'artefact **halow-webcfg** : il contient `halow-webcfg.bin`.

**Option B : compiler en local (Linux)**
```sh
make SDK=<chemin de hgSDK-v1.6.4.3-38054-wnb> CROSS=<toolchain>/bin/csky-elfabiv2-
```
Les versions exactes du SDK et de la chaîne de compilation, figées et vérifiées par
SHA‑256, sont dans [`.github/workflows/build.yml`](.github/workflows/build.yml).

### 2. Flasher

Utilisez [RNode_Halow_OTA_Flasher](https://github.com/I-AM-ENGINEER/RNode_Halow_OTA_Flasher) :

1. Branchez **un seul pont** au PC, sur un réseau avec DHCP.
2. Le pont d'origine apparaît avec le type « HGIC ».
3. Choisissez **Flash RAW**, sélectionnez `halow-webcfg.bin`, attendez `OK flash done`.
4. Ne coupez jamais l'alimentation pendant l'écriture.

La mise à jour OTA par Ethernet fait partie de la bibliothèque Taixin, qui n'est pas
modifiée : le même outil peut ensuite flasher une nouvelle version, ou le firmware d'origine.

### 3. Premier accès

| | |
|---|---|
| Adresse | Donnée par votre serveur DHCP (nom `halow-xxxxxx`). Sans DHCP, au bout de 20 s : adresse de secours **192.168.200.N**, avec N = 20 + (dernier octet de la MAC mod 200) |
| Identifiant | `admin` / `admin` : à changer, un bandeau le rappelle |
| Journal série | L'adresse s'affiche au démarrage : `webcfg: http://…/` |

Dès qu'un nœud est accessible, la page **Nœuds** donne l'adresse de tous les autres.

**Réinitialisation usine** : *Système → Réinitialisation usine* dans l'interface, ou **bouton
Pair maintenu 15 s** (un appui court lance toujours l'appairage). Dans *Système → Bouton
Pair*, le bouton peut aussi servir uniquement à la réinitialisation (maintenu 10 s, sans
appairage) ou être désactivé. Tout est effacé, mot de
passe compris ; le nœud revient en DHCP avec `admin` / `admin`.

Les réglages radio sont **enregistrés, puis appliqués par un redémarrage** (environ 10 s).
Les réglages réseau de l'interface d'administration sont appliqués à chaud.

---

## Réglementation (Europe, 863–868 MHz)

Dans l'UE, le HaLow relève de la catégorie « transmission de données large bande » de la
recommandation CEPT ERC/REC 70‑03 (annexe 3, bande a1 ; décision UE 2022/180, bande 84) :
**863–868 MHz, 25 mW (14 dBm) PAR, largeur occupée de plus de 600 kHz et d'au plus 1 MHz**,
cycle d'utilisation d'au plus **10 % pour les points d'accès et 2,8 % pour les autres
appareils**, avec accès poli au spectre. Cela correspond à des **canaux de 1 MHz**
(863,5, 864,5, 865,5, 866,5, 867,5 MHz). Le plan de canaux « EU » de Taixin utilise ces
mêmes cinq canaux, et seulement 866,0 MHz en 2 MHz.

> ⚠️ **Les canaux de 1 MHz ne fonctionnent pas sur les ponts testés jusqu'ici** (Anjielo
> TXW8301 868 MHz, SDK Taixin v1.6.4.3) : voir [Limitations connues](#limitations-connues).
> Les canaux plus larges (2 MHz et plus) sortent de la catégorie ci-dessus. Ni la pile
> radio ni ce firmware ne limitent le cycle d'utilisation.

L'interface signale les canaux hors de 863–868 MHz et une puissance supérieure à 14 dBm,
mais **le respect de la réglementation de votre pays reste de votre responsabilité**. Ceci
n'est pas un avis juridique.

---

## Limitations connues

- **La largeur de canal de 1 MHz ne fonctionne pas** sur les ponts testés jusqu'ici
  (Anjielo TXW8301 868 MHz, SDK Taixin v1.6.4.3), même sur la grille en ,5 MHz avec le
  canal primaire à 0. Le 2 MHz et le 8 MHz fonctionnent. La cause n'est pas encore connue ;
  les retours sur d'autres matériels sont les bienvenus (ticket « Hardware report »).
  Le MCS10 n'existant qu'en 1 MHz, il est inutilisable lui aussi.
- Le 4 MHz n'a pas été testé sur du vrai matériel.

## Limites

- **8 stations** au maximum par point d'accès (fixé dans la bibliothèque Taixin).
- **Mémoire** : tout le firmware s'exécute en SRAM. Le tampon de réception radio passe de
  120 Ko à 64 Ko (minimum du SDK) pour laisser des tampons au pont. La compilation affiche
  un budget mémoire et échoue si la file de paquets du pont devient trop petite
  (`tools/mem_check.py`). Version 1.2 : environ 84 Ko de file de paquets (firmware d'origine : 158 Ko).
- **Rôle** : par défaut, le rôle reste imposé par le bouton ou la broche du boîtier, comme
  avec le firmware d'origine. La case « Forcer ce rôle » le prend dans la configuration.

---

## Fonctionnement

```
Ethernet ── gmac_bus.c ─┬─ pont Taixin WNB (libtxw4002a.a, intact) ── radio HaLow
                        │      ▲ trames radio destinées au nœud
                        └─ webcfg : file sans verrou → lwIP 2.1 (NO_SYS)
                                    → HTTP + API JSON → wnb_config / flash
```

L'interface d'administration a sa propre adresse MAC et sa propre IP, joignables des deux
côtés du pont. Le trafic des utilisateurs ne passe jamais par lwIP.

| Chemin | Contenu |
|---|---|
| `webcfg/` | Le configurateur : interception des trames, liaison lwIP, serveur HTTP, API JSON, ping/traceroute, liaison avec le SDK |
| `webcfg/lwip/` | lwIP 2.1 (variante Taixin, licence BSD), avec les changements listés dans `README.webcfg` |
| `www/index.html` | L'interface (embarquée compressée en gzip dans le firmware) |
| `patches/sdk-webcfg.patch` | Les crochets ajoutés à 3 fichiers du SDK (`main.c`, `device.c`, `gmac_bus.c`), appliqués à la compilation |
| `tools/` | Empaqueteur d'image (identique à l'octet près à `makecode.exe` de Taixin), intégration de la page, contrôle du budget mémoire |
| `tests/` | Tests unitaires, fuzzing, banc Linux (TAP + liaison radio simulée), tests de l'API et de l'interface |

**Les structures du SDK** sont relevées dans les données DWARF de l'ELF officiel Taixin
et vérifiées à la compilation par `_Static_assert`. Avant de compiler, la CI vérifie que
l'empaqueteur reconstruit l'image officielle Taixin **à l'octet près**.

### API JSON

Tous les points d'entrée sont sous `/api/` et demandent une authentification. Les requêtes
POST exigent aussi l'en‑tête `X-Webcfg: 1`. Principaux points d'entrée : `status`, `config`,
`radio`, `network`, `system`, `password`, `nodes`, `align`, `history`, `scan`, `noise`, `sta`,
`group`, `diag`, `reboot`, `factory`. La liste complète est en tête de
[`webcfg/webcfg_api.c`](webcfg/webcfg_api.c).

La découverte des nœuds utilise des diffusions UDP sur les ports 48555 et 48556.

---

## Tests

Le cœur, lwIP et le serveur web se compilent aussi pour Linux (`tests/hostsim`) et tournent
sur une interface TAP, avec une liaison radio simulée entre deux nœuds :

```sh
make -C tests/hostsim
# voir ensuite l'en-tête de chaque script de tests/ pour la mise en place
python3 tests/api_test.py 10.99.0.2      # 60 contrôles de l'API
python3 tests/api_v11_test.py            # outils, stations, multicast, configuration de groupe
python3 tests/api_v12_test.py            # ping, traceroute, DNS
python3 tests/ui_test.py                 # parcours complet de l'interface dans Chrome (Playwright)
```

Tous les tests tournent sous ASan/UBSan. La CI lance aussi les tests unitaires et
300 000 entrées JSON aléatoires.

---

## Contribuer

Les rapports de bugs, les retours matériels (« fonctionne sur mon pont XYZ ») et les
*pull requests* sont les bienvenus. Voir [CONTRIBUTING.md](CONTRIBUTING.md). Pour une
faille de sécurité : [SECURITY.md](SECURITY.md).

## Licence

Le code propre à HaLow WebCfg est publié sous **licence MIT** ([LICENSE](LICENSE)).
Les éléments tiers (lwIP, SDK Taixin) gardent leurs propres conditions : voir
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Le SDK Taixin **n'est pas** inclus dans
ce dépôt : la compilation le télécharge depuis le dépôt public de LilyGO.

## Avertissement

Ce projet n'est affilié ni à Taixin, ni à Anjielo, ni à LilyGO. Flasher un firmware tiers
peut annuler votre garantie et, dans de rares cas, rendre un appareil inutilisable. Vous
l'utilisez à vos risques.

## Remerciements

- [RNode_Halow_Firmware](https://github.com/I-AM-ENGINEER/RNode_Halow_Firmware) et son
  outil OTA, qui ont montré que ces ponts se reflashent par Ethernet.
- [LilyGO T‑Halow‑P4](https://github.com/Xinyuan-LilyGO/T-Halow-P4) pour la publication du SDK Taixin.
- [lwIP](https://savannah.nongnu.org/projects/lwip/).
