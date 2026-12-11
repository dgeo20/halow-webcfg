# Changelog / Journal des versions

🇬🇧 All notable changes. Each entry is in English, then in French.
🇫🇷 Les changements notables. Chaque entrée est en anglais, puis en français.

## 1.2.6 — 2026-12-11

**EN**
- Radio rate: fixed the received MCS (its nibbles were swapped) and the width decoding
  (S1G SIG encoding: 0 = 2 MHz, 1 = 4 MHz, 2 = 8 MHz), checked on a real bridge.
- A station that fell back to 192.168.200.x because its radio link was not up yet now
  retries DHCP as soon as the link comes up, instead of waiting up to 60 s.

**FR**
- Débit radio : correction du MCS reçu (moitiés d'octet inversées) et du décodage de la
  largeur (codage SIG S1G : 0 = 2 MHz, 1 = 4 MHz, 2 = 8 MHz), vérifié sur un vrai pont.
- Une station passée sur son adresse de secours 192.168.200.x parce que sa liaison radio
  n'était pas encore établie relance le DHCP dès que la liaison monte, au lieu d'attendre
  jusqu'à 60 s.

## 1.2.5 — 2026-12-11

**EN**
- Radio rate of each station: MCS and width used to send to it (with the matching PHY rate),
  MCS and width of what it sends, and SNR, read from Taixin's rate control.
- Frame aggregation setting (Radio → Advanced, same as `AT+AGGCNT` but saved), with the
  value currently in use.

**FR**
- Débit radio de chaque station : MCS et largeur utilisés pour lui émettre (avec le débit
  physique correspondant), MCS et largeur de ce qu'elle émet, et SNR, lus dans le contrôle
  de débit Taixin.
- Réglage de l'agrégation des trames (Radio → Avancé, comme `AT+AGGCNT` mais enregistré),
  avec la valeur en service.

## 1.2.4 — 2026-12-11

**EN** — Pair button function, in System: pairing with factory reset after 15 s (default,
same as the stock firmware for pairing), factory reset only after 10 s (no pairing), or disabled.
**FR** — Fonction du bouton Pair, dans Système : appairage avec réinitialisation après 15 s
(par défaut, appairage comme le firmware d'origine), réinitialisation seulement après 10 s
(sans appairage), ou désactivé.

## 1.2.3 — 2026-12-10

**EN**
- Factory reset with the **Pair button held for 15 s** (radio settings, web settings and password).
- Connection time of each station (or of the link to the AP in station role).
- The primary 1 MHz channel is kept inside the channel width (an invalid value broke 1 MHz operation).

**FR**
- Réinitialisation usine en **maintenant le bouton Pair 15 s** (réglages radio, réglages web et mot de passe).
- Durée de connexion de chaque station (ou de la liaison avec le point d'accès en rôle Station).
- Le canal primaire 1 MHz reste dans la largeur du canal (une valeur invalide empêchait le 1 MHz de fonctionner).

## 1.2.2 — 2026-12-10

**EN** — Extra ACK timeout for long links (Radio → Advanced, same as `AT+ACKTMO`), with a
helper that computes it from the link distance; also in the group configuration.
The interface now keeps at most 2 requests in flight and retries failed reads (the node
serves 3 connections; a busy page could show "Failed to fetch").
**FR** — Délai ACK supplémentaire pour les longues liaisons (Radio → Avancé, équivalent de
`AT+ACKTMO`), avec une aide qui le calcule depuis la distance ; aussi dans la configuration de groupe.
L'interface limite les requêtes simultanées à 2 et réessaie les lectures échouées (le nœud
sert 3 connexions ; une page chargée pouvait afficher « Failed to fetch »).

## 1.2.1 — 2026-12-10

**EN**
- First public release.
- The three modified SDK files are no longer stored in the repository: they are copied
  from the SDK and patched at build time (`patches/sdk-webcfg.patch`).
- System heap gauge: orange from 85 %, red from 95 % (this heap is mostly used by the
  Taixin radio stack and normally sits around 75 %).
- Bilingual documentation, contribution guide, security policy, issue templates.

**FR**
- Première publication.
- Les trois fichiers modifiés du SDK ne sont plus stockés dans le dépôt : ils sont copiés
  depuis le SDK et modifiés à la compilation (`patches/sdk-webcfg.patch`).
- Jauge du tas système : orange à partir de 85 %, rouge à partir de 95 % (ce tas sert
  surtout à la pile radio Taixin et tourne normalement autour de 75 %).
- Documentation bilingue, guide de contribution, politique de sécurité, modèles de tickets.

## 1.2.0 — 2026-12-10

**EN**
- New dark interface: side menu, dashboard (signal gauge, stations, traffic, system), link topology.
- French / English interface, remembered by the browser; English by default for non-French browsers.
- Ping and traceroute from the bridge (ICMP), by IP or host name.
- DNS: server given by DHCP, set by hand, or the gateway.
- Bridge packet pool: about 84 KB (was 99 KB in 1.1).

**FR**
- Nouvelle interface sombre : menu latéral, tableau de bord (jauge de signal, stations, trafic, système), topologie des liaisons.
- Interface en français ou en anglais, choix mémorisé ; anglais par défaut si le navigateur n'est pas en français.
- Ping et traceroute depuis le pont (ICMP), par IP ou par nom.
- DNS : serveur fourni par le DHCP, saisi à la main, ou passerelle.
- File de paquets du pont : environ 84 Ko (99 Ko en 1.1).

## 1.1.1 — 2026-12-10

**EN** — RAM card: system heap and bridge packet pool, current value and peak since boot.
**FR** — Carte Mémoire : tas système et file de paquets du pont, valeur actuelle et pic depuis le démarrage.

## 1.1.0 — 2026-12-10

**EN**
- Tools: full-screen antenna alignment (0.5 s, best value, beep), site survey, noise floor per channel.
- 15-minute link history (RSSI, EVM, frames/s), chip temperature.
- Station management (disconnect, unpair), "paired stations only" whitelist.
- Multicast settings (MCS, width, copies, clear channel, multicast-to-unicast).
- Group configuration from the Nodes page.

**FR**
- Outils : pointage d'antenne plein écran (0,5 s, meilleure valeur, bip), scan de site, bruit de fond par canal.
- Historique de la liaison sur 15 minutes (RSSI, EVM, trames/s), température de la puce.
- Gestion des stations (déconnecter, désappairer), liste blanche « appairées seulement ».
- Réglages multicast (MCS, largeur, copies, canal libre, conversion en unicast).
- Configuration de groupe depuis la page Nœuds.

## 1.0.0 — 2026-12-09

**EN** — First version: web interface on every node (radio, security, network, nodes,
system), DHCP with fallback address, node discovery, password and CSRF protection, safe mode.
**FR** — Première version : interface web sur chaque nœud (radio, sécurité, réseau, nœuds,
système), DHCP avec adresse de secours, découverte des nœuds, mot de passe et protection CSRF, mode sans échec.
