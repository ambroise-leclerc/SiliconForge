# L’agent dans la fenêtre : le serveur MCP

Le client lancé dans l’onglet **Terminal** (Claude Code, Codex, OpenCode) reçoit les outils `siliconforge` : il charge
le firmware qu’il vient de compiler dans l’émulation affichée, appuie sur un bouton du breadboard, mesure une broche ou
lance un scénario, et la personne voit chacune de ces actions dans la fenêtre. La décision est décrite dans
l’[ADR 0011](adr/0011-agent-mcp.md).

## Ce que voit la personne

- La **carte** et les **instruments** montrent l’effet des actions : firmware chargé, LED allumée, PWM capturée.
- Le journal **Agent**, en tête de l’onglet **Bench**, liste chaque appel, du plus récent au plus ancien : heure,
  outil, arguments et résultat (en rouge pour un refus). Quand l’onglet Bench n’est pas affiché, le nombre d’appels
  non vus s’affiche sur l’onglet.
- Un essai lancé par l’agent (`bench_run`) s’ouvre dans le panneau **Bench**, comme un essai lancé par la personne.
- Ce que l’agent construit se voit comme ce que la personne construit : un composant ajouté apparaît avec l’animation de pose, un fil se tend d’une extrémité à l’autre en 200 ms, et ce qui est ajouté ou modifié a un halo `--accent` qui s’estompe en 1,2 s. Un `batch` est rejoué en séquence (80 ms entre deux éléments, 1,5 s au plus) alors que le C++ l’applique d’un coup. La vue se déplace, et recule au besoin sans jamais zoomer, pour montrer ce que l’agent vient de faire, sauf si la personne est en train de la manipuler.
- Le journal résume en clair chaque appel des outils du circuit (« Added resistor-1 and 1 wire », « Removed 2 wires », « Searched the catalog: 3 types found »). La ligne d’un `circuit_edit` porte un bouton **Undo**, actif tant que son édition est la dernière, et éclaire au survol ce qu’elle a ajouté ou modifié (ce qu’elle a retiré n’est plus sur la plaque). Les éditions de l’agent entrent dans le même historique : `Ctrl+Z` les annule.
- Une édition reçue pendant que la personne glisse un composant, un fil ou un lasso n’est dessinée qu’à la fin du geste. Le geste est alors vérifié par le C++ comme tout placement : s’il vise un trou que l’agent vient de prendre, il est refusé.
- **Let the agent drive** : décoché, les outils qui modifient l’émulation (dont `circuit_edit`, `circuit_undo`, `circuit_redo`, `circuit_new` et `circuit_save`) sont refusés et l’agent reçoit un message
  qui l’explique. Les lectures (`status`, `read_pins`, `measure`, `serial_read`, `bench_*`) restent permises.

## Les outils

| Outil | Arguments | Effet |
| --- | --- | --- |
| `status` | | MCU, ce que la puce est (`environment` : `mcu` ou `fpga`), horloge, temps simulé, marche ou pause, firmware, composants et leurs états (`settable` : modifiable par `set_component`), la révision du circuit (`circuitRevision`), le nombre de diagnostics (`diagnostics`) et, pour `status` seul, `howTo` : les étapes pour la puce de la fenêtre (circuit, programme, compilation, chargement, vérification). Mistral Vibe ne transmet pas les instructions du serveur au modèle, et son modèle gratuit (Mistral Medium 3.5) n’en tire pas parti : sa description (« à appeler en premier ») et `howTo` portent le même guidage |
| `load_firmware` | `path`, `run` (vrai par défaut) | Charge un fichier Intel HEX ou ELF du projet (chemin relatif), depuis le reset, puis le lance |
| `load_design` | `design`, `constraints`, `run` (vrai par défaut) | Pour un FPGA : charge une netliste du projet (le JSON que Yosys écrit après sa synthèse générique) et les contraintes qui placent ses ports (`.cst`), depuis le reset, puis la lance. Refusé quand la puce de la fenêtre est un microcontrôleur |
| `build` | `run` (vrai par défaut) | Lance les commandes de construction du manifeste du projet ([`siliconforge.json`](PROJECT.md#construire-le-projet)), puis charge ce qu’il nomme et le lance. **Seulement les commandes que la personne a approuvées dans la fenêtre** : sinon l’outil est refusé avec ces commandes, et la personne appuie sur Build dans la section Build. Rend `status` (`built`, `failed`, `stopped` quand la personne l’a arrêtée, `notLoaded` et sa raison), les diagnostics des outils, la fin de ce que chaque commande a écrit (4 000 caractères au plus, `outputCut` quand c’est coupé), `usage` et `timing` quand le manifeste nomme ces rapports, et l’état de l’émulation (`emulation`). Absent du service |
| `run`, `pause`, `reset` | | Comme les boutons de la fenêtre ; `reset` relance la capture et la sortie série |
| `set_component` | `component`, `state`, `value` | `{"component": "button-d2", "state": "pressed", "value": 1}` maintient le bouton, `0` le relâche ; un potentiomètre va de 0 à 1 ; un choix prend aussi son mot (`{"component": "pad", "state": "key", "value": "5"}`, `""` pour aucun) |
| `set_waveform` | `component`, `samples`, `period` (s) | Programme l’onde arbitraire d’un générateur de signaux et la sélectionne : 2 à 4096 échantillons en volts (±20 V), chacun tenu `period / nombre`. Un sinus, un carré ou un triangle se règlent avec `set_component` (`waveform`, `frequency`, `amplitude`, `offset`, `duty`, `enabled`). Une demande que l’horloge du MCU ne peut pas suivre est refusée avec la raison, avant tout changement ([CIRCUITS.md](CIRCUITS.md#générateur-de-signaux)) |
| `set_voltage` | `pin`, `volts` | Applique une tension par le potentiomètre qui alimente la broche, sinon par une sonde |
| `serial_send` | `text` | Envoie du texte à l’USART0 |
| `serial_read` | `from` (0 par défaut) | Texte émis par l’USART0 depuis le reset ; `next` indique où reprendre |
| `read_pins` | | Niveau (`low`, `high`, `floating`), direction et tension de chaque broche |
| `measure` | `pin`, `quantity`, `window` (s, 0,001 par défaut, 10 au plus) | Rapport cyclique (%), fréquence (Hz) ou période (s), calculés sur les fronts de la capture, datés au cycle près, avec les règles du [banc](BANC.md#mesures). En marche, la fenêtre commence à l’appel et la réponse arrive quand elle est écoulée ; en pause, c’est la dernière fenêtre de la capture |
| `circuit_get` | | Le circuit courant : carte, puce, composants (identifiant, type, `at` : le trou de chaque borne, propriétés) et fils, et `nets` : pour chaque trou utilisé, ce que porte son net (une broche du microcontrôleur comme `D13`, `5 V`, `GND`, ou `null`) |
| `catalog_search` | `query`, `category`, `limit` (10 par défaut) | Les types du catalogue qui correspondent (« led », « 4k7 », « résistance ») : nom, description, bornes, propriétés avec unités et bornes, variantes (`presets`), pose de référence. Sans `query` : les catégories et leurs effectifs |
| `circuit_find_place` | `type`, `near` (un trou `h12`, une broche `D13` ou un point de carte `@D13`), `rotation` | Jusqu’à cinq poses libres pour ce type, que `circuit_edit` accepte et où rien d’autre n’arrive, les plus proches de `near` d’abord |
| `circuit_edit` | `operations` (1 à 64 opérations de `circuit::apply`) | Les applique en un `batch` (tout ou rien, une entrée d’historique que `Ctrl+Z` annule). Rend les identifiants créés (`created`), ceux des éléments ajoutés ou modifiés (`touched`), la révision, un `summary` en clair et les `diagnostics` du circuit (avec la correction proposée, qui est elle-même une opération). Un refus nomme l’opération (son rang à partir de 1), la règle et le trou, suggère la suite (« Call circuit_find_place for a free spot ») et ne change rien |
| `circuit_undo`, `circuit_redo` | | Défait ou refait la dernière édition, quelle qu’en soit l’autrice ; rendent la révision |
| `circuit_new` | `name`, `mcu`, `board` (colonnes) | Fait un circuit vide ; ce que la personne n’avait pas enregistré est gardé en brouillon |
| `circuit_save` | `path` (un `.json` dans le projet) | Écrit le circuit ; un chemin hors du projet est refusé ; un fichier présent est remplacé |
| `bench_list` | | Scénarios de `scenarios/` et essais de `.siliconforge/runs/` |
| `bench_run` | `scenario`, `load`, `evidence` (booléens faux par défaut) | Lance un scénario avec son propre MCU, comme `siliconforge bench run`, sur le fil du panneau Bench ; renvoie le verdict et les mesures. Avec `load`, charge ensuite le circuit et le firmware du scénario dans l’émulation de la fenêtre et les lance (`loaded`), sauf si la personne garde la main (`notLoaded` dit pourquoi). Avec `evidence`, renvoie aussi le rapport et la trace de cet essai. `siliconforge bench run`, lancé dans le terminal de la fenêtre, utilise les deux options |
| `bench_open` | `run` | Le rapport d’un essai |

Une erreur de l’agent (argument manquant, composant inconnu, chemin hors du projet, fenêtre trop longue) lui revient
comme résultat de l’appel (`isError`), avec un message qui dit quoi corriger.

### Avec un FPGA

Quand la puce de la fenêtre est un FPGA, `status` le dit (`environment`) et ses étapes (`howTo`) sont celles d’un
design : écrire du Verilog et ses contraintes, obtenir la netliste, la charger. Deux chemins :

- **Le projet a un manifeste qui nomme des commandes** : `build` les lance et charge le design. L’accord sur ces
  commandes reste celui de la personne : elle l’a donné dans la fenêtre (section Build), pour ces commandes exactement,
  depuis le lancement de l’application. Sans cet accord, ou si les commandes ont changé, `build` est refusé et rend les
  commandes à approuver ; l’agent le dit à la personne, qui appuie sur Build. L’agent ne peut pas approuver à sa place.
- **Sinon** : l’agent lance la synthèse générique dans son terminal, puis `load_design` charge la netliste.

Une construction se fait une à la fois dans le dossier, qu’elle vienne de la fenêtre ou de l’agent. Elle va à son
terme ou à sa limite de temps : l’outil ne l’interrompt pas.

## Construire un circuit

La boucle recommandée à un agent : `circuit_get` (ce qui est posé, et ce que porte chaque net), `catalog_search` (le type voulu et ses propriétés), `circuit_find_place` (où le poser), `circuit_edit` (poser, câbler, régler), lire les `diagnostics` rendus (une LED sans résistance arrive avec sa correction), puis `circuit_save` et `bench_run` d’un scénario qui vérifie le comportement.

Rappels que les descriptions des outils donnent au modèle : un trou s’écrit `e6`, `T+12` ou `B-3` (un rail) ; **une bande de cinq trous (`a`–`e` ou `f`–`j` d’une colonne) est un seul conducteur**, comme un rail ; deux bornes de pièces sur la même bande sont reliées.

Exemple de dialogue, « ajoute un bouton sur D2 et une LED sur D9 » :

1. `circuit_get` → la carte compte 30 colonnes, `nets` dit que `j9` porte `D2` et `j16` porte `D9`.
2. `catalog_search {"query": "button"}` → `push-button`, bornes `a` et `b` ; `catalog_search {"query": "led"}` → `led`, bornes `anode` et `cathode`.
3. `circuit_find_place {"type": "push-button", "near": "D2"}` → `{"places": [{"at": {"a": "c11", "b": "c13"}}, …]}` ; `circuit_find_place {"type": "led", "near": "D9"}` → `{"places": [{"at": {"anode": "f17", "cathode": "f18"}}, …]}`.
4. `circuit_edit` avec `[{"op":"add","type":"push-button","at":{"a":"c11","b":"c13"}}, {"op":"addWire","from":"j9","to":"b11"}, {"op":"addWire","from":"a13","to":"B-13"}, {"op":"add","type":"led","at":{"anode":"f17","cathode":"f18"}}, {"op":"addWire","from":"j16","to":"j17"}, {"op":"addWire","from":"j18","to":"T-18"}]` → `created`, `summary` « Added push-button-1, led-1 and 4 wires », et le diagnostic `led-without-resistor` avec sa correction « Add a 220 Ω resistor ».
5. `circuit_edit` avec l’opération de la correction → plus de diagnostic ; `circuit_save {"path": "circuits/button-led.json"}`.

## Le serveur

Depuis la migration de [#240](https://github.com/ambroise-leclerc/SiliconForge/issues/240), le serveur est le MCP de
l’application de WebFront (`webfront::mcp::serve`, [WebFront 1.5](WEBFRONT-1.5.md)) ; SiliconForge n’y déclare que ses
outils.

- Adresse : `http://127.0.0.1:<port>/mcp`, sur un port à lui, affichée au démarrage. `--mcp-port <port>` le fixe ; sans
  l’option, un port libre est pris. Le serveur n’existe que si l’interface écoute sur une adresse de bouclage.
- Transport : Streamable HTTP de MCP, **révision 2025-11-25 seulement**. `initialize` ouvre une session
  (`Mcp-Session-Id`, 16 au plus), que le client ferme par `DELETE`. Une requête est limitée à 60 000 octets.
- Authentification : `Authorization: Bearer <jeton>`. Sans le bon jeton, la réponse est 401. Une requête qui porte un
  en-tête `Origin` est refusée.
- Jeton : 256 bits tirés au hasard à chaque lancement. Pour un jeton fixe, définir `SILICONFORGE_MCP_TOKEN` (32 à 1024
  caractères ASCII visibles, sans espace) avant de lancer la fenêtre ; un jeton plus court est refusé au démarrage.
- Un appel dure 10 minutes au plus.

Chaque session du terminal reçoit `SILICONFORGE_MCP_URL` et `SILICONFORGE_MCP_TOKEN`. Les clients sont configurés à
leur lancement, sans rien écrire dans leur configuration :

| Client | Configuration passée | Vérifié (2026-12-14, macOS arm64) |
| --- | --- | --- |
| Claude Code | `--mcp-config` (en-tête `Bearer ${SILICONFORGE_MCP_TOKEN}`, développé par le client) | 2.1.346 : les trois appels réussissent |
| Codex | `-c mcp_servers.siliconforge.url=…`, `-c mcp_servers.siliconforge.bearer_token_env_var=…` | codex-cli 0.177.4 : les trois appels réussissent |
| OpenCode | `OPENCODE_CONFIG_CONTENT` (en-tête `Bearer {env:SILICONFORGE_MCP_TOKEN}`) | 2.4.3 : les trois appels réussissent |
| Mistral Vibe | `VIBE_MCP_SERVERS` (JSON ; jeton par `api_key_env`, en-tête `X-SiliconForge-Client`, `prompt` : conseil d’usage que Vibe montre au modèle) | 3.2.0 : `initialize` (2025-11-25), 23 outils listés, session fermée ; **appels d’outils non vérifiés**, le service du modèle ayant répondu 429 |

La recette ([#247](https://github.com/ambroise-leclerc/SiliconForge/issues/247)) : une fenêtre sans affichage
(`--no-browser`) sur un projet temporaire, et chaque client lancé sans interface avec la configuration ci-dessus, pour
appeler `status`, `load_firmware` puis `bench_run` avec `load`. Avec **Let the agent drive** décoché, `load_firmware` est
refusé (« The application does not allow writes now ») et `bench_run` rend son verdict sans rien charger (`notLoaded`).
Sous Linux (x86-64, 2026-12-15), même méthode : Claude Code 2.1.347, codex-cli 0.177.4 et OpenCode 1.18.14 (modèle gratuit) appellent `status`, `load_firmware` et `bench_list` avec succès ; `bench_run` avec `load` rend `pass` et charge le circuit et le firmware du scénario (appelé en MCP direct). Mistral Vibe 3.2.2 (GLM 5.3) appelle `status` et `load_firmware` ; en mode sans interface il refuse `bench_run` et parfois `bench_list`, faute d’approbation, et Mistral Medium 3.5 n’était pas ouvert au compte d’essai : ces appels restent à voir dans une session interactive. Sous Windows 11 (x64, 2026-12-15, MSVC, Ninja, Release, fenêtre `--no-browser` sur un projet temporaire), Claude Code 2.1.347 et codex-cli 0.172.0 appellent `status`, `load_firmware` puis `bench_run` avec `load` (`pass`, circuit et firmware du scénario chargés), avec la configuration que la fenêtre passe aux clients, le jeton venant de `SILICONFORGE_MCP_TOKEN`. Codex sans interface refuse les outils qui écrivent (« MCP tool call requires approval ») tant que `-c mcp_servers.siliconforge.tools.<outil>.approval_mode="approve"` ne les approuve pas. OpenCode et Mistral Vibe ne sont pas installés sur cette machine : non essayés sous Windows. Le lancement à la main depuis l’onglet **Terminal** n’a pas été fait.

Sur Mistral Vibe 3.2.2 (2026-11-19, ancien serveur), « faites clignoter une LED sur D8 » utilisait les outils avec GLM
5.3 ; avec Mistral Medium 3.5 le modèle écrivait un croquis Arduino sans les appeler (#223).

### Clients à service partagé

OpenCode 2 confie son travail à un service d’arrière-plan (`opencode serve --service`) et Codex peut le confier à un
démon `app-server`. Démarré ailleurs, ce serveur n’a ni le serveur MCP de la fenêtre ni ses variables : l’agent ignore
alors que la fenêtre existe ([#169](https://github.com/ambroise-leclerc/SiliconForge/issues/169)). L’application lit
donc `--help` du client installé (5 s au plus) et, si l’option y est nommée, le lance avec un serveur privé :
`opencode --standalone`, `codex --no-daemon`. Une version qui ne connaît pas l’option est lancée sans elle. Le service
de la personne n’est ni arrêté ni reconfiguré, et deux fenêtres ont chacune leurs clients : l’application lancée depuis
le terminal d’une autre fenêtre n’en hérite pas `SILICONFORGE_MCP_URL` ni `SILICONFORGE_PROJECT`.

Vérifié le 2026-12-03 sous macOS (arm64), avec un faux serveur MCP, de fausses variables et, pour OpenCode et Codex,
un service isolé lancé au préalable hors du client :

| Client | Sans option | Avec la ligne de lancement de la fenêtre |
| --- | --- | --- |
| OpenCode 2.4.3 | le serveur MCP de la fenêtre ne reçoit aucune requête | `--standalone` : `initialize` et `tools/list` reçus ; la commande de l’agent a les `SILICONFORGE_*` et part du projet |
| Codex 0.172.0 | rejoint le démon : le jeton présenté est celui de l’environnement du démon | `-c …` ou `--no-daemon` : `initialize` avec le jeton de la fenêtre ; environnement des commandes non observé (pas de compte dans l’essai) |
| Claude Code 2.1.335 | pas de service partagé pour une session au premier plan | `claude -p --mcp-config` : `initialize` reçu, la commande de l’agent a `SILICONFORGE_MCP_URL` |
| Mistral Vibe 3.2.0 | `--help` ne propose aucun service partagé | connexion et environnement des commandes non vérifiés |

De bout en bout le même jour (interface servie au navigateur, service OpenCode 2.4.3 préexistant et isolé, modèle
gratuit) : dans chacune de deux fenêtres, l’agent a chargé le firmware de sa fenêtre par `load_firmware` et `printenv
SILICONFORGE_MCP_URL` a donné l’adresse de cette fenêtre ; aucun serveur privé ne restait après **Close client**.

Pour reproduire le cas d’OpenCode : `opencode service start` depuis un terminal ordinaire, puis ouvrir la fenêtre,
**Terminal**, OpenCode, et demander à l’agent l’état de l’émulation (outil `status`).

### Client qui n’a pas rejoint la fenêtre

Claude Code, Codex, OpenCode et Mistral Vibe reçoivent à leur lancement un en-tête `X-SiliconForge-Client` avec le serveur MCP. Si le
client ouvert dans l’onglet **Terminal** ne s’est pas connecté au serveur (`initialize`) après 20 s, un message le dit au-dessus du
terminal ; il disparaît dès que le client se connecte. Le client peut aussi attendre une réponse de la personne
(confiance dans le dossier, connexion, mise à jour). L’en-tête a été reçu le 2026-12-03 de Claude Code 2.1.335, Codex 0.172.0 et
OpenCode 2.4.3, et de Mistral Vibe 3.2.2 le 2026-12-09.

### Une seule fenêtre

Les instructions du serveur MCP demandent à l’agent de charger le firmware dans la fenêtre ouverte (`load_firmware`) et
de ne pas lancer `siliconforge`. En garde-fou, `siliconforge` lancé depuis le terminal d’une fenêtre qui répond encore
(`SILICONFORGE_MCP_URL` et `SILICONFORGE_MCP_TOKEN`) refuse d’en ouvrir une autre et dit quoi faire ;
`--new-window` passe outre. La fenêtre ainsi ouverte tire son propre jeton : celui qu’elle hérite est celui de l’autre
(un jeton choisi par `SILICONFORGE_MCP_TOKEN` n’est repris que si `SILICONFORGE_MCP_URL` n’est pas défini). `bench`, `--headless` et `--no-browser` ne sont pas concernés. Ce garde-fou ne suffit pas
seul : un client qui n’a pas les variables y échappe, d’où le serveur privé ci-dessus.

### Client lancé hors de la fenêtre

Un client lancé ailleurs (ou Mistral Vibe si `VIBE_MCP_SERVERS` ne convient pas) a besoin d’un jeton et d’un port fixes :
`export SILICONFORGE_MCP_TOKEN=…` (32 caractères au moins, par exemple `openssl rand -hex 32`), puis
`siliconforge --mcp-port 9003`. Le jeton permet d’appeler tous les outils : le garder hors du projet et des arguments.
Pour Mistral Vibe, ajouter à `~/.vibe/config.toml` :

```toml
[[mcp_servers]]
name = "siliconforge"
transport = "streamable-http"
url = "http://127.0.0.1:9003/mcp"
auth = { type = "static", api_key_env = "SILICONFORGE_MCP_TOKEN", api_key_format = "Bearer {token}" }
```

Le client demande l’autorisation d’utiliser chaque outil selon ses propres règles : en mode par défaut, Claude Code
pose la question à la première utilisation d’un outil `siliconforge`.

## Qualification

- `ctest -R siliconforge_bridge_tests` (cas `[mcp]`) : liste des outils et de leurs schémas, résultats et erreurs,
  interrupteur, journal, annulation, fermeture de la fenêtre pendant un appel, jeton, client qui a rejoint la fenêtre,
  configuration de chaque client. Le protocole et le transport sont ceux de WebFront, testés par WebFront.
- `ctest -R UI-Agent` (fenêtre native, Linux) : le shell du terminal, dans le rôle du client, appelle les outils avec
  `curl` (`tests/ui/mcp-call.sh`). Le test vérifie le firmware chargé et lancé, la LED D13 allumée par le bouton, la mesure de 75 %, la pastille
  de l’onglet, l’interrupteur qui refuse un `reset` et laisse lire, l’essai ouvert dans le panneau Bench et le refus
  d’un mauvais jeton.
