# Le démonstrateur en ligne : `siliconforge --saas`

`siliconforge --saas` sert SiliconForge à des visiteurs : chaque visite de `/` ouvre une session à l’URL `/s/<id>/`,
avec sa propre émulation et son propre répertoire de travail ([README](../README.md#en-service-en-ligne)). Le même
exécutable tourne en local, pour le développement et les tests, et sur un serveur, derrière Caddy qui ne fait que
terminer TLS. Les décisions sont celles de l’[ADR 0012](adr/0012-double-nature-et-mode-saas.md) (décisions 5 et 7).

L’exécutable suffit : l’interface (`ui/`) y est embarquée, et il ne lit rien dans les sources. Les sessions sont
rangées dans un répertoire de données, seul endroit où le service écrit.

## En local, en une commande

Depuis la racine du dépôt, après la [compilation](../README.md#essayer-siliconforge) :

```sh
./build/apps/siliconforge/siliconforge --saas
```

Le site est servi sur <http://localhost:8080/>, et les sessions sont rangées dans `.siliconforge/sessions/`, que Git
ignore. Ctrl+C arrête le service après avoir enregistré l’état de chaque session ; au redémarrage, les liens des
sessions les rouvrent.

Pour modifier l’interface sans recompiler, `--ui ui` sert les fichiers du dépôt devant ceux de l’exécutable : un
rechargement de la page suffit à voir un changement. Sans `--ui`, l’exécutable sert l’interface qu’il embarque,
celle de sa compilation.

Les specs UI de la session (`tests/ui/saas.spec.js`, `sessions*.spec.js`) visent ce même exécutable, avec un
répertoire de données dans l’arbre de compilation : `ctest --test-dir build -R 'UI-Saas|UI-Sessions'`.

## Configuration

Chaque option a une variable d’environnement, lue seulement avec `--saas`. Une option de la ligne de commande remplace
sa variable, y compris `--origin` : les origines de la ligne de commande ne s’ajoutent pas à celles de
`SILICONFORGE_ORIGIN`. Une valeur refusée arrête le service en nommant la variable.

| Option | Variable | Rôle | Par défaut |
| --- | --- | --- | --- |
| `--address <ip>` | `SILICONFORGE_ADDRESS` | adresse d’écoute | `127.0.0.1` |
| `--port <port>` | `SILICONFORGE_PORT` | port HTTP (`WEBFRONT_PORT` vient ensuite) | `8080` |
| `--data <rép>` | `SILICONFORGE_DATA` | où les sessions sont rangées (`<rép>/sessions/<id>/`) | `.siliconforge` |
| `--origin <url>` | `SILICONFORGE_ORIGIN` | origine publique des pages, répétable (variable : séparées par des espaces ou des virgules) | aucune |
| `--max-sessions <n>` | `SILICONFORGE_MAX_SESSIONS` | émulations en mémoire ; au-delà, « serveur complet » | nombre de cœurs |
| `--grace <s>` | `SILICONFORGE_GRACE` | délai avant l’arrêt d’une émulation sans page connectée | 600 |
| `--max-pending <n>` | `SILICONFORGE_MAX_PENDING` | sessions distribuées jamais ouvertes, gardées 10 minutes en mémoire | 1 024 |
| `--max-stored-sessions <n>` | `SILICONFORGE_MAX_STORED_SESSIONS` | sessions enregistrées sur le disque | 10 000 |
| `--session-days <j>` | `SILICONFORGE_SESSION_DAYS` | une session inutilisée depuis ce délai est supprimée | 30 |
| `--max-speed <facteur>` | `SILICONFORGE_MAX_SPEED` | vitesse d’émulation la plus haute qu’une page peut demander | 1 (temps réel) |
| `--ui <rép>` | `SILICONFORGE_UI` | fichiers servis devant l’interface embarquée (développement) | aucun |

Le circuit, le microcontrôleur et le firmware de la ligne de commande (`--circuit`, `--mcu`, `--mcu-file`, le fichier
de firmware) sont ceux de chaque nouvelle session.

### L’origine des pages

La page ouvre un WebSocket vers le service, qui n’accepte que les pages de son origine : `http://127.0.0.1:8080` pour une
écoute sur `127.0.0.1:8080`. Sur une adresse de bouclage (ou `0.0.0.0`), `http://localhost:<port>` est aussi accepté
quand le port est fixé. Derrière un proxy, le navigateur voit une autre origine, `https://forge.example.org` : elle se
déclare avec `--origin https://forge.example.org` (ou `SILICONFORGE_ORIGIN`). Une origine absente de la liste fait
échouer la connexion de la page, et le journal du service affiche
`WebFront: WebSocket Origin rejected by content policy`.

## Sur un serveur, en HTTPS

Le service écoute sur `127.0.0.1:8080` ; [Caddy](https://caddyserver.com/) reçoit le HTTPS sur le port 443, obtient et
renouvelle le certificat du domaine, et relaie chaque requête, WebSocket compris. Caddy ne connaît pas les sessions.
Les fichiers de [`deploy/`](../deploy) sont les modèles de cette installation :

| Fichier | Installé dans | Rôle |
| --- | --- | --- |
| [`siliconforge.service`](../deploy/siliconforge.service) | `/etc/systemd/system/` | le service systemd durci |
| [`siliconforge.env`](../deploy/siliconforge.env) | `/etc/siliconforge/` | les options du service |
| [`Caddyfile`](../deploy/Caddyfile) | `/etc/caddy/` | le relais HTTPS |

La procédure suppose un serveur Ubuntu 26.04 (GCC 16 est dans ses paquets), un nom de domaine dont l’enregistrement DNS
`A` (ou `AAAA`) désigne le serveur, et les ports 80 et 443 ouverts : Caddy en a besoin pour obtenir le certificat.

### 1. Compiler

Le service n’ouvre jamais de fenêtre : la compilation se passe de WebKitGTK et de tout environnement graphique.

```sh
sudo apt install git cmake ninja-build gcc-16 g++-16
git clone https://github.com/ambroise-leclerc/SiliconForge.git
cd SiliconForge
CC=gcc-16 CXX=g++-16 cmake -S . -B build -G Ninja -DWEBFRONT_AUTODETECT_NATIVE=OFF -DSILICONFORGE_BUILD_TESTS=OFF
cmake --build build --target siliconforge
sudo cmake --install build --component siliconforge --prefix /usr/local
```

L’exécutable est `/usr/local/bin/siliconforge`. Il peut aussi être compilé ailleurs, sur une machine de même
distribution, puis copié : il ne dépend que de la bibliothèque C++ du système.

### 2. Installer le service

```sh
sudo install -m 644 deploy/siliconforge.service /etc/systemd/system/
sudo install -d /etc/siliconforge
sudo install -m 644 deploy/siliconforge.env /etc/siliconforge/
sudoedit /etc/siliconforge/siliconforge.env   # SILICONFORGE_ORIGIN=https://<votre domaine>
sudo systemctl daemon-reload
sudo systemctl enable --now siliconforge
systemctl status siliconforge
```

Le service tourne sous un utilisateur créé par systemd (`DynamicUser`), qui n’écrit que dans `/var/lib/siliconforge`
(`StateDirectory`, d’où `SILICONFORGE_DATA`). L’unité applique l’isolation de la décision 5 de l’ADR :

- `NoNewPrivileges`, `ProtectSystem=strict`, `ProtectHome`, `PrivateTmp`, `PrivateDevices`, aucune capacité, un
  filtre d’appels système (`@system-service`) et les familles d’adresses IP et Unix seulement ;
- des quotas pour le service entier, que toutes les sessions partagent : `MemoryMax=2G`, `CPUQuota=200%`,
  `TasksMax=256`. À adapter au serveur, avec `--max-sessions`, qui borne les émulations en mémoire ;
- `Restart=on-failure` : un défaut du simulateur arrête toutes les sessions, systemd relance le service, et chaque
  session repart de son état enregistré.

`systemctl stop` envoie SIGTERM : le service cesse de servir, enregistre l’état de chaque session et se termine.

### 3. Installer Caddy

```sh
sudo apt install caddy
sudo install -m 644 deploy/Caddyfile /etc/caddy/Caddyfile
sudoedit /etc/caddy/Caddyfile                 # remplacer forge.example.org par votre domaine
sudo systemctl reload caddy
```

Le site est alors servi sur `https://<votre domaine>/`. Le `Caddyfile` n’a pas de directive `log` : Caddy n’écrit pas de
journal d’accès, où l’identifiant des sessions figurerait. Le service, lui, le masque dans son journal
(`journalctl -u siliconforge`). Une limite de débit par adresse, si elle devient nécessaire, revient à Caddy, qui voit
l’adresse réelle du client (ADR 0012, décision 3).

## Mettre à jour

```sh
cd SiliconForge
git pull
cmake --build build --target siliconforge
sudo cmake --install build --component siliconforge --prefix /usr/local
sudo systemctl restart siliconforge
```

Le redémarrage enregistre les sessions, puis le nouveau service les rouvre depuis leur répertoire, le microcontrôleur
repartant d’un reset. Le circuit revient avec ses modifications, enregistrées ou non, mais sans son historique
d’annulation. Un `session.json` d’une version que le service ne connaît pas n’empêche pas l’ouverture : la
session part de ce qui a pu être relu, et la page dit ce qui manque. Après une modification de `deploy/`, réinstallez
les fichiers concernés, puis `sudo systemctl daemon-reload` pour l’unité.

## Purger les sessions abandonnées

La purge est automatique : au démarrage puis toutes les heures, le service supprime les sessions inutilisées depuis
`--session-days` jours (30 par défaut). La date d’une session est celle de la dernière modification de son
`session.json`, écrit à chaque changement et à l’arrêt de son émulation. Une session ouverte n’est jamais supprimée.

Pour purger plus tôt, baissez `SILICONFORGE_SESSION_DAYS` et redémarrez le service. Pour tout effacer :

```sh
sudo systemctl stop siliconforge
sudo rm -rf /var/lib/private/siliconforge/sessions
sudo systemctl start siliconforge
```

Avec `DynamicUser`, systemd range les données dans `/var/lib/private/siliconforge`, et `/var/lib/siliconforge` y
mène par un lien. La place occupée se lit avec `sudo du -sh /var/lib/private/siliconforge/sessions` : chaque session a
au plus 16 Mio et 256 fichiers de projet (l’éditeur et le banc), auxquels s’ajoute son état : firmware, microcontrôleur,
`session.json` et dix brouillons de circuit au plus, moins de 8 Mio. `--max-stored-sessions` borne leur nombre.

## Dépannage

| Symptôme | Cause |
| --- | --- |
| La page reste « disconnected », le journal dit `WebSocket Origin rejected` | l’origine du navigateur n’est pas déclarée : `SILICONFORGE_ORIGIN` |
| Caddy répond `502` | le service est arrêté, ou n’écoute pas sur l’adresse du `Caddyfile` : `systemctl status siliconforge` |
| Pas de certificat | le DNS ne désigne pas encore le serveur, ou les ports 80 et 443 sont fermés : `journalctl -u caddy` |
| La page « serveur complet » | `--max-sessions` émulations en mémoire, ou `--max-stored-sessions` sessions sur le disque |
| `siliconforge: SILICONFORGE_… is refused` au démarrage | la valeur de la variable est invalide ; `siliconforge --help` décrit chaque option |
