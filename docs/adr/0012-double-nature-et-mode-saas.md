# ADR 0012 — La double nature de SiliconForge et le mode SaaS

- Statut : proposée
- Date : 2026-11-25, mise à jour le 2026-11-29 pour WebFront 1.3.0
- Épique : #90 (stories #92, #93, #94, #95)

## Contexte

SiliconForge est un poste de travail : la fenêtre native, ou le navigateur avec `--browser` et `--no-browser`. Un
processus contient **une** `Simulation`, et `WebBridge` envoie son état à toutes les pages connectées. Le démonstrateur
SaaS de l'épique #90 demande la même application en service en ligne : chaque visite obtient sa propre émulation,
identifiée par une URL `/s/<id>/`, retrouvée plus tard et partageable.

Plusieurs fonctions supposent que l'application tourne pour son propriétaire, sur sa machine :

- le terminal d'agent (`sf.terminal.*`, pseudoterminal, [ADR 0009](0009-poste-agentique.md)) ;
- le serveur MCP (`/mcp/`, [ADR 0011](0011-agent-mcp.md)) ;
- l'éditeur (`sf.files.*`) et le banc (`sf.bench.*`, [ADR 0010](0010-banc-programmable.md)), qui travaillent dans
  `std::filesystem::current_path()` et son `scenarios/` ;
- les chemins de la ligne de commande (`--circuit <fichier>`, `--mcu-file`, le firmware).

Ce que WebFront fournit, vérifié dans ses sources :

- **Jusqu'à la 1.2.0**, `WebFrontBridge.defaultUrl()` ouvrait le WebSocket sur `ws(s)://<host>`, sans chemin, un
  `WebFront` n'avait qu'un ensemble de fonctions (`cppFunction`) et de pages (`onUIStarted`), et seul un chemin sous
  `/webfront/services/` était masqué dans les journaux. C'est ce qui a conduit aux demandes de la décision 4.
- **Depuis la 1.3.0** (épinglée par #105, [bilan](../WEBFRONT-1.3.md)), les cinq évolutions de la décision 4 sont
  livrées :
  - le WebSocket s'ouvre dans le répertoire de la page (`wss://host/s/<id>/`), et `ui.path()` donne ce chemin, relatif
    à l'espace ;
  - les **espaces** existent : `app.spaces("/s/", resolver)` déclare la famille, le résolveur crée un
    `WebFront::Space` (`std::make_unique<WebFront::Space>(app, "/s/", segment)`) ou renvoie la réponse qui le refuse,
    et `space.onLastUIClosed(...)` signale la fermeture de la dernière page ;
  - `app.addSecretPrefix("/s/")` masque dans les journaux le segment qui suit un préfixe, hors de
    `/webfront/services/` ; une famille d'espaces masque toujours le sien ;
  - `contentPolicy.referrerPolicy`, `noSniff` et `htmlCacheControl` règlent les en-têtes des pages ;
  - `webfront_embed_directory(app ui CLASS AppUI)` embarque `ui/` dans l'exécutable, et
    `fs::DocumentRootFirstFSWith<AppUI>` garde un `ui/` sur disque devant elle pendant le développement.
- Il n'a ni client TCP ni relais HTTP/WebSocket : une passerelle sur WebFront demanderait de les écrire.
- Il sert le HTTPS lui-même (TLS 1.3 intégré, [WebFront ADR-024](https://github.com/ambroise-leclerc/WebFront/blob/develop/docs/adr/ADR-024-tls-integre.md)),
  mais sa documentation le réserve aux réseaux maîtrisés tant qu'il n'est pas audité.

## Décision

### 1. Une session, c'est une émulation et un répertoire de travail

La double nature tient dans un seul objet. Une **session** réunit une `Simulation`, un `WebBridge` et un **répertoire
de travail**, avec des **capacités** fixées à sa création :

| | Poste (aujourd'hui) | SaaS |
| --- | --- | --- |
| Sessions par processus | une | plusieurs, une par `/s/<id>/` |
| Répertoire de travail | le répertoire courant (le projet) | `<données>/sessions/<id>/` |
| Fenêtre native | oui, sauf `--browser` / `--no-browser` | non |
| Terminal d'agent, serveur MCP | oui, sur une adresse de bouclage | non |
| Contenu téléversé, vitesse | sans limite | plafonnés |

Ce qui est commun aux deux modes, et ne change pas : le cœur, les MCU, les circuits, les instruments, le moteur du banc
et toutes les fonctions `sf.*` qui agissent sur l'émulation. Ce qui dépend du poste : la fenêtre, le pseudoterminal,
le serveur MCP et le répertoire courant.

Le code l'exprime par des **options**, pas par des modules ni des interfaces virtuelles :

- `WebBridge` reçoit le répertoire de travail et une structure `Capabilities` (`terminal`, `agent`,
  `uploadLimit`, `maxSpeed`…) au lieu de lire `current_path()` et de déduire le terminal de l'adresse d'écoute.
  `Project`, `bench::list/open/run` et `terminal::registerClients` reçoivent ce répertoire en paramètre.
- Une fonction retirée n'est **pas enregistrée** : la page reçoit l'erreur « fonction inconnue » de WebFront, comme
  aujourd'hui pour le serveur MCP quand l'interface n'écoute pas sur une adresse de bouclage. Aucun test « si SaaS »
  ne reste dans le corps des fonctions.
- `sf.mode()` renvoie les capacités de la session (JSON) : la page masque l'onglet Terminal et les commandes absentes
  au lieu de laisser des boutons qui échouent.

Le poste devient le cas particulier d'une seule session, dont le répertoire est le projet et qui a toutes les
capacités. La persistance de la décision 6 lui servira aussi (rouvrir le dernier circuit et ses réglages).

### 2. Surface exposée en mode SaaS

| Fonctions | Mode SaaS |
| --- | --- |
| `sf.chip`, `sf.mcus`, `sf.selectMcu`, `sf.circuit`, `sf.circuits`, `sf.selectCircuit`, `sf.component.set`, `sf.component.move`, `sf.screen`, `sf.examples`, `sf.loadExample`, `sf.signals`, `sf.run`, `sf.pause`, `sf.step`, `sf.reset`, `sf.serialSend`, `sf.setPin`, `sf.setVoltage`, `sf.addBreakpoint`, `sf.clearBreakpoints`, `sf.agent.state` | conservées (`sf.agent.state` répond `enabled: false`) |
| `sf.setSpeed` | limitée : au plus `maxSpeed` (temps réel par défaut) ; « aussi vite que possible » (0) est refusé |
| `sf.loadFirmware` | limitée : au plus 1 Mio de HEX ou d'ELF |
| `sf.loadMcu`, `sf.loadCircuit` | limitées : contenu téléversé seulement, au plus 256 Kio de JSON |
| `sf.files.*` | limitées au répertoire de la session, avec les contrôles de chemin existants (pas de chemin absolu, de `..`, de `.git`, de lien qui sort), et un quota (16 Mio, 256 fichiers) |
| `sf.bench.list`, `sf.bench.open`, `sf.bench.run` | limitées au `scenarios/` et aux preuves de la session ; un essai à la fois par session, durée simulée plafonnée (60 s) |
| `sf.terminal.*`, `sf.agent.drive`, route `/mcp/` | retirées |
| `--circuit <fichier>`, `--mcu-file`, firmware en argument | lus au démarrage par l'administrateur, comme valeurs initiales des nouvelles sessions ; jamais un chemin venu du navigateur |

Les limites sont des options de l'exécutable, avec des valeurs par défaut prudentes. Un dépassement est refusé par une
`BridgeError` dont le message dit la limite.

### 3. Sessions identifiées par l'URL, sans cookie

- **Identifiant** : 128 bits tirés du générateur du système (`getentropy`, `BCryptGenRandom`), écrits en base32
  minuscule sans remplissage (26 caractères). La base32 survit à une recopie à la main et aux outils qui changent la
  casse. `std::random_device` n'est pas retenu : la norme ne le garantit pas cryptographique.
- **Création** : `GET /new/` tire un identifiant, le range parmi les sessions **en attente**, en mémoire seulement, et
  répond `303` vers `/s/<id>/`. La page `/` y mène d'elle-même : WebFront 1.3.0 refuse une route sur `/`, qui sert
  `index.html`, dont le premier script, `/lobby/gate.js` (servi par le seul mode service), arrête la lecture de la page
  et part pour `/new/` avant qu'elle se connecte (#152). Les autres pages hors de toute session (`/index.html`) y
  trouvent `sf.mode()` à `"lobby"` et font de même ([WebFront #740](https://github.com/ambroise-leclerc/WebFront/issues/740)
  demande une route sur `/`, et [WebFront #741](https://github.com/ambroise-leclerc/WebFront/issues/741) le statut `303`). Rien n'est écrit sur le disque : le répertoire de la session (un `session.json` avec
  sa date) n'est créé qu'à la connexion du premier WebSocket, qui démarre aussi l'émulation. Un robot qui suit le lien
  ne coûte qu'une entrée en mémoire.
- **Création bornée** : `GET /` étant public et sans authentification, chaque étape a sa limite, pour qu'une boucle de
  requêtes n'épuise ni la mémoire ni le disque. Les sessions en attente sont au plus `--max-pending` (1 024 par défaut)
  et expirent après 10 minutes ; au-delà, la plus ancienne est oubliée. Les sessions enregistrées sur le disque sont
  au plus `--max-stored-sessions` (10 000 par défaut), chacune bornée par les quotas de la décision 2 ; au-delà, une
  nouvelle connexion reçoit la page « serveur complet » (`503`) et les sessions existantes restent ouvertes. Une
  limite de débit par adresse, si elle devient nécessaire, revient au proxy (Caddy, décision 7), qui voit l'adresse
  réelle du client.
- **Session inconnue ou expirée** : `/s/<id>/` qui n'est ni en attente ni enregistrée répond `404` avec une page qui
  l'explique et propose d'ouvrir une nouvelle session. La page « serveur complet » (`503`) se recharge d'elle-même toutes les
  5 secondes. Un identifiant n'est jamais accepté parce qu'il est bien formé :
  seul le serveur en crée.
- **Expiration** : une session utilisée est purgée 30 jours après sa dernière activité (`--session-days`). La purge
  tourne au démarrage puis toutes les heures.
- **Partage** : le lien donne tous les droits, et l'interface le rappelle à côté du bouton qui le copie. Les liens en
  lecture seule et la copie (« fork ») d'une session partagée sont reportés : le second se réduira à copier un
  répertoire.
- **Fuites du lien** : les pages portent `Referrer-Policy: no-referrer`, et l'identifiant n'apparaît pas dans les
  journaux du serveur.

### 4. Pas de passerelle : un seul exécutable sert toutes les sessions

`siliconforge --saas` est l'unique processus du service. Il sert le site, crée les sessions à la demande et héberge
chacune dans un **espace** WebFront attaché au préfixe `/s/<id>/`. Chaque session garde son propre fil d'émulation
(`Simulation`), comme aujourd'hui. Lancer le service, c'est lancer cet exécutable :

```sh
siliconforge --saas                     # http://localhost:8080, sessions dans .siliconforge/sessions/
siliconforge --saas --address 0.0.0.0 --port 8080 --data /var/lib/siliconforge --origin https://forge.example.org
```

`WebBridge` est déjà un modèle sur le type de l'application (`WebBridge<App>`), et il n'appelle de l'application que
`cppFunction`, `onUIStarted`, `subscribeUIClosed` et `addRoute`. `WebFront::Space` offre ces quatre fonctions : le
pont s'y attache sans changement, et deux sessions ne partagent ni fonctions ni pages. Le serveur MCP et le terminal
sont déjà conditionnés à `app.allowsPtyPages()` et `app.port()`, qu'un espace n'a pas : sous un espace, ils ne sont
pas enregistrés, ce qui rejoint la décision 2. Les fonctions de l'application restent visibles des pages de tous les
espaces (celles d'un espace masquent seulement les homonymes) : en mode SaaS, l'application elle-même n'en enregistre
aucune, et elle est créée avec `allowPtyPages = false`.

Cette décision a demandé à WebFront des évolutions générales, suivies chacune dans une issue et **livrées dans
WebFront 1.3.0** :

1. **Espaces d'application par préfixe de chemin** ([WebFront #671](https://github.com/ambroise-leclerc/WebFront/issues/671)).
   `app.spaces("/s/", resolver)` : une requête HTTP ou un WebSocket dont le chemin commence par `/s/<segment>/`
   appartient à l'espace `<segment>`, servi comme s'il était à la racine. Le résolveur, appelé pour un segment encore
   inconnu, crée le `WebFront::Space` ou renvoie la réponse qui le refuse (page 404, serveur complet). L'espace a ses
   propres fonctions, ses pages et ses routes relatives (`space.addRoute`). Les fichiers du `documentRoot` sont servis
   sous le préfixe. `space.onLastUIClosed(...)` prévient l'application quand la dernière page d'un espace se ferme,
   pour qu'elle l'arrête après un délai.
2. **WebSocket sur le chemin de la page** ([WebFront #672](https://github.com/ambroise-leclerc/WebFront/issues/672)).
   `WebFrontBridge.defaultUrl()` garde le répertoire de `location.pathname` (`wss://host/s/<id>/`), le serveur
   rattache la connexion à l'espace de ce chemin, et `ui.path()` rend ce répertoire relatif à l'espace. À la racine,
   rien ne change.
3. **Segment secret hors des journaux** ([WebFront #673](https://github.com/ambroise-leclerc/WebFront/issues/673)).
   `app.addSecretPrefix("/s/")` : le segment qui suit le préfixe n'est jamais journalisé (fichiers, routes, WebSocket
   et leurs erreurs), comme `secretPath` sous `/webfront/services/`. Une famille d'espaces masque toujours le sien.
4. **En-têtes de déploiement** ([WebFront #674](https://github.com/ambroise-leclerc/WebFront/issues/674)).
   `contentPolicy.referrerPolicy = "no-referrer"`, `contentPolicy.noSniff` et `contentPolicy.htmlCacheControl`
   règlent les en-têtes des pages et des réponses générées, à côté de la politique d'origine déjà configurable
   (`bridgeAllowedOrigins`).
5. **Interface embarquée** ([WebFront #675](https://github.com/ambroise-leclerc/WebFront/issues/675)).
   `webfront_embed_directory(app ui CLASS AppUI)` embarque `ui/` dans l'exécutable, en CMake pur, pour qu'un seul
   fichier suffise au déploiement ; `fs::DocumentRootFirstFSWith<AppUI>` sert un `ui/` sur disque devant elle en
   développement. Depuis #95, l'exécutable embarque `ui/` et ne lit plus rien dans les sources ; `--ui <rép>` sert un
   répertoire devant l'interface embarquée.

Les espaces servent d'autres applications que SiliconForge : un tableau de bord par appareil, un atelier par élève,
une démonstration par visiteur.

### 5. Isolation et quotas

L'isolation est celle du **processus du service**, pas celle de chaque session :

- **Système** : un utilisateur dédié, sous systemd, avec `NoNewPrivileges`, `ProtectSystem=strict`,
  `ReadWritePaths=<données>`, `PrivateTmp`, `MemoryMax`, `CPUQuota` et `TasksMax`. Le firmware n'est jamais exécuté :
  le cœur l'interprète. Le risque est un défaut du simulateur, pas un code natif de l'utilisateur.
- **Sessions actives** : au plus `--max-sessions` émulations en mémoire (par défaut, le nombre de cœurs). Au-delà, la
  page dit que le serveur est complet. Une session sans page connectée est arrêtée 10 minutes après la dernière
  (`--grace`), après enregistrement.
- **Temps de calcul** : une session occupe au plus un fil, et la vitesse plafonnée au temps réel le garde le plus
  souvent bien en dessous d'un cœur. Les essais du banc passent par une file commune de `max(1, cœurs / 2)` fils.
- **Panne** : un défaut du simulateur arrête toutes les sessions. systemd relance le service, et chaque session
  repart de son état enregistré (décision 6). C'est le prix accepté pour un démonstrateur.

Un processus par session (utilisateur dédié, rlimits, cgroups) ou un conteneur par session est reporté au service de
production. La frontière d'une session est déjà tracée par la décision 4 : la déplacer dans un processus fils
changera l'hôte de l'espace, pas le pont.

### 6. Persistance d'une session

Le répertoire d'une session contient :

```text
<données>/sessions/<id>/
  session.json      # version du format, dates, MCU, circuit, firmware, vitesse, états des composants, réglages de la page
  .session/firmware.hex|elf  # le dernier firmware chargé
  .session/mcu.json          # un MCU téléversé (sf.loadMcu)
  src/              # les sources de l'éditeur (sf.files.*)
  scenarios/  .siliconforge/runs/   # le banc de la session
```

- `session.json` décrit le circuit **complet**, déplacements de composants compris, ou nomme un circuit intégré. Les
  réglages des instruments et des sondes appartiennent à la page : elle les confie au pont (`sf.session.save`,
  JSON opaque d'au plus 64 Kio) qui les rend à la reconnexion.
- L'écriture suit les changements, regroupés sur une seconde, puis a lieu à l'arrêt de la session. Elle est atomique
  (fichier temporaire puis renommage).
- Au retour sur l'URL, une session encore en mémoire est retrouvée telle quelle, émulation comprise. Sinon elle est
  rechargée depuis son répertoire et le microcontrôleur repart d'un **reset**, firmware chargé. Un `session.json`
  illisible ou d'une version inconnue n'empêche pas l'ouverture : la session part de ce qui a pu être relu et la page
  le signale.
- `session.json` porte un numéro de format (2 ; le format 1 de #93 ne gardait que la date). Ce qui est relu des
  fichiers de la session respecte les limites d'un envoi de la page (décision 2), et un nom de fichier lu dans
  `session.json` n'est jamais suivi : seuls `firmware.hex`, `firmware.elf`, `mcu.json` et leur seconde place
  (`firmware-2.hex`…) sont lus, dans `.session/`. `session.json` et `.session/` sont réservés : l'éditeur de la
  session ne les liste ni ne les écrit, pour qu'un fichier du projet ne soit jamais pris pour l'état, ni l'inverse. Un
  nouveau firmware s'écrit à la place que l'état sur le disque ne nomme pas : jusqu'au renommage du nouveau
  `session.json`, l'ancien état reste entier.
- Une session dont l'émulation s'arrête encore n'est rouverte qu'une fois son dernier état écrit : d'ici là, son URL
  répond une page qui réessaie chaque seconde.
- **Pas d'instantané du cœur** pour le démonstrateur. Reprendre au cycle près demanderait de sérialiser les registres,
  la SRAM, l'EEPROM, chaque périphérique, l'échéancier et l'état du circuit, pour chaque MCU de l'architecture
  multi-cible ([ADR 0001](0001-architecture-multi-cible.md)). Le délai de grâce couvre le retour rapide, qui est le cas
  courant. Un `Mcu::snapshot()` servira plus tard aussi le banc (points de départ reproductibles) et le débogueur.

### 7. Déploiement

- **Local** : `siliconforge --saas` sert `http://localhost:8080`, avec les sessions dans `.siliconforge/sessions/`,
  déjà ignoré par Git. Ni conteneur ni script. Les specs UI visent ce même exécutable.
- **VPS** : le même exécutable, en service systemd (décision 5), derrière **Caddy** pour le HTTPS et ses certificats
  automatiques (`reverse_proxy 127.0.0.1:8080`). Caddy ne fait que terminer TLS : il ne connaît pas les sessions.
  `--origin https://<domaine>` déclare l'origine publique au pont. Quand le TLS intégré de WebFront sera qualifié
  pour Internet, Caddy deviendra facultatif.
- Les options ont un équivalent en variables d'environnement (`SILICONFORGE_DATA`, `SILICONFORGE_MAX_SESSIONS`…), lues
  avec `--saas` seulement ; l'option de la ligne de commande l'emporte. Sur une adresse de bouclage,
  `http://localhost:<port>` est une origine admise à côté de celles de `--origin`.
- [`docs/SAAS.md`](../SAAS.md) décrit l'installation, la mise à jour et la purge ; `deploy/` contient l'unité systemd,
  le fichier d'options et le `Caddyfile`. SIGTERM (`systemctl stop`) enregistre les sessions avant la fin du service.

## Alternatives écartées

- **Caddy ou nginx avec un orchestrateur** qui lance un `siliconforge --saas` par session sur un port de bouclage :
  trois pièces à installer et à maintenir (proxy, orchestrateur, application), une attribution de ports, un relais
  WebSocket qui ne connaît pas les sessions. Le déploiement local ne serait plus un seul exécutable, et WebFront
  n'apprendrait rien.
- **Passerelle C++ sur WebFront qui lance un processus par session** : elle donne l'isolation par processus, mais
  demande à WebFront un client TCP, un relais HTTP et WebSocket, et la supervision de processus fils. C'est la suite
  naturelle si la production l'exige ; les espaces (décision 4) en sont la première marche, car ils tracent déjà la
  frontière d'une session.
- **Un cookie de session** : il empêche de partager une session par son lien et d'en ouvrir deux dans le même
  navigateur.
- **Un conteneur par session** : le plus isolé, mais lourd à démarrer et sans objet tant que le firmware est
  interprété et non exécuté.

## Conséquences

- Le démonstrateur se lance avec un seul exécutable, en local comme sur le VPS, où seul Caddy s'y ajoute.
- WebFront a gagné, dans sa 1.3.0, les espaces, le WebSocket sous un chemin, les segments secrets, les en-têtes de
  déploiement et l'interface embarquée. Ces évolutions servent toute application multi-utilisateur, pas seulement SiliconForge.
- Les sessions d'un service partagent un processus : un défaut du simulateur les arrête toutes, et la persistance les
  relance.
- Le poste local ne change pas de comportement. Il reçoit son répertoire de travail et ses capacités explicitement au
  lieu de les déduire de `current_path()` et de l'adresse d'écoute.

## Suivi dans l'épique

| Story | Décisions |
| --- | --- |
| #92 Option `--saas` | 1, 2 |
| #93 Sessions par URL | 3, 4 (WebFront #671, #672, #673, #674) |
| #94 Persistance et reprise | 6 |
| #95 Déploiement | 5, 7 (WebFront #675) |
