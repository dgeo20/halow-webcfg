## HaLow WebCfg 1.2.6

🇬🇧 **First public release.** A standalone web interface for Taixin TXW8301 HaLow Ethernet
bridges, on every node, without any server. Taixin's radio stack is kept unchanged.

- Dark dashboard with signal gauge, link topology, 15‑minute history, temperature and RAM usage
- Full radio settings: role, SSID, WPA‑PSK, channels, width, power, MCS, multicast, ACK timeout for long links
- Tools: antenna alignment, site survey, noise per channel, ping and traceroute
- Group configuration of several nodes, station management, node discovery
- French / English interface

**Tested on:** Anjielo HaLow bridge, TXW8301, 868 MHz.
**Flash one bridge first** with [RNode_Halow_OTA_Flasher](https://github.com/I-AM-ENGINEER/RNode_Halow_OTA_Flasher) (Flash RAW).
Default login: `admin` / `admin`.

**Known limitation:** 1 MHz channels do not work on the bridges tested so far (2 and 8 MHz do).
In the EU, HaLow's regulatory entry only covers channels up to 1 MHz, 14 dBm ERP and a limited
duty cycle: see the README before any deployment.

---

🇫🇷 **Première publication.** Une interface web autonome pour les ponts Ethernet HaLow
Taixin TXW8301, sur chaque nœud, sans aucun serveur. La pile radio Taixin n'est pas modifiée.

- Tableau de bord sombre : jauge de signal, topologie des liaisons, historique sur 15 minutes, température et RAM
- Réglages radio complets : rôle, SSID, WPA‑PSK, canaux, largeur, puissance, MCS, multicast, délai ACK pour les longues liaisons
- Outils : pointage d'antenne, scan de site, bruit par canal, ping et traceroute
- Configuration de plusieurs nœuds d'un coup, gestion des stations, découverte des nœuds
- Interface en français et en anglais

**Testé sur :** pont HaLow Anjielo, TXW8301, 868 MHz.
**Flashez d'abord un seul pont** avec [RNode_Halow_OTA_Flasher](https://github.com/I-AM-ENGINEER/RNode_Halow_OTA_Flasher) (Flash RAW).
Identifiant par défaut : `admin` / `admin`.

**Limitation connue :** les canaux de 1 MHz ne fonctionnent pas sur les ponts testés jusqu'ici
(le 2 et le 8 MHz fonctionnent). Dans l'UE, la catégorie réglementaire du HaLow ne couvre que
des canaux d'au plus 1 MHz, 14 dBm PAR et un temps d'émission limité : lisez le README avant
tout déploiement.
