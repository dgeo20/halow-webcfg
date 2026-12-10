# Security policy / Politique de sécurité

## English

Please **do not open a public issue** for a security problem. Use GitHub's private
reporting instead: **Security → Report a vulnerability** on this repository.
You should get an answer within a few days.

Scope: the web interface and its API (authentication, CSRF, input parsing), node
discovery and the group configuration. The Taixin radio stack and OTA updater are
outside this project.

Good practice when deploying:
- change the default `admin` password on every node;
- keep the management interface on a trusted network: it uses plain HTTP;
- use WPA-PSK encryption with a random 64-hex key on the radio link.

## Français

Merci de **ne pas ouvrir de ticket public** pour un problème de sécurité. Utilisez le
signalement privé de GitHub : **Security → Report a vulnerability** sur ce dépôt.
Vous devriez obtenir une réponse sous quelques jours.

Périmètre : l'interface web et son API (authentification, CSRF, analyse des entrées),
la découverte des nœuds et la configuration de groupe. La pile radio Taixin et l'outil de
mise à jour OTA sont hors du projet.

Bonnes pratiques de déploiement :
- changez le mot de passe `admin` par défaut sur chaque nœud ;
- gardez l'interface d'administration sur un réseau de confiance : elle est en HTTP simple ;
- activez le chiffrement WPA-PSK avec une clé aléatoire de 64 caractères hexadécimaux.
