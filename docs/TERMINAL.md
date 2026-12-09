# Terminal agentique

L’onglet **Terminal** de la colonne de droite ouvre, dans la fenêtre, le client agentique installé par
l’utilisateur (Claude Code, Codex, OpenCode ou Mistral Vibe) dans le répertoire du projet, ou le shell de
l’utilisateur. La colonne a trois onglets : **Bench** (le banc, le moniteur série et le CPU), **Terminal** et
**Sources** ([éditeur](EDITOR.md)). Choisir Terminal ou Sources élargit la colonne et rétrécit la carte et les
instruments ; les flèches du clavier passent d’un onglet à l’autre, et la fenêtre retient le dernier choisi.

Chaque client reçoit à son lancement le serveur MCP de la fenêtre : ses outils `siliconforge` agissent sur l’émulation
affichée, et chaque appel s’affiche dans le journal de l’onglet Bench ([guide](AGENT-MCP.md),
[ADR 0011](adr/0011-agent-mcp.md)). La décision est décrite dans l’[ADR 0009](adr/0009-poste-agentique.md).

Le client tourne dans un pseudo-terminal natif fourni par WebFront (PTY sous Linux et macOS, ConPTY sous Windows,
[WebFront #613](https://github.com/ambroise-leclerc/WebFront/issues/613)) et s’affiche avec xterm.js. Il garde ses
commandes, ses raccourcis et sa connexion au fournisseur : SiliconForge ne les voit pas.

## Comportement

- **Quels programmes.** L’application nomme les programmes ; la page n’envoie jamais de ligne de commande. Un client
  est proposé s’il est trouvé dans le `PATH` de l’application, sinon il apparaît grisé (« not installed »). Le shell
  est `$SHELL` (`COMSPEC` sous Windows) ; il sert aux commandes du banc comme `siliconforge bench`.
- **Environnement.** Le client reçoit l’environnement de l’application (`HOME`, `PATH`, sa configuration, ses
  variables de fournisseur) et démarre dans le répertoire de travail de SiliconForge, c’est-à-dire le projet. Les
  variables qui désignent la session d’où l’application a été lancée en sont retirées : `TERM_PROGRAM*`, `VSCODE_*`,
  `CLAUDECODE` et les `CLAUDE_CODE_*` de session (`SSE_PORT`, `SESSION_ID`, `MESSAGING_*`...), `ENABLE_IDE_INTEGRATION`.
  Pour OpenCode : `OPENCODE_EDITOR_SSE_PORT` (il lit aussi `CLAUDE_CODE_SSE_PORT` pour trouver l’éditeur), `ZED_TERM`
  et ses marques `OPENCODE*`. Pour Vibe : `VIBE_SESSION`. Aucune variable de ce genre n’a été trouvée pour Codex ; les
  réglages (`CODEX_HOME`, `MISTRAL_API_KEY`, `VIBE_HOME`, `OPENCODE_CONFIG`...) sont conservés.
  Lancé depuis le terminal de VSCodium où tournait Claude Code, le client embarqué se rattachait sinon à l’IDE de cette
  session et la lui prenait (« switched to another Claude Code session »).
- **Serveur privé.** OpenCode et Codex peuvent confier leur travail à un service partagé de la machine, qui ne connaît
  pas la fenêtre. Ils sont lancés avec `--standalone` et `--no-daemon` quand leur version le propose
  ([détails et versions vérifiées](AGENT-MCP.md#clients-à-service-partagé)). `SILICONFORGE_MCP_URL` et
  `SILICONFORGE_PROJECT` hérités d’une autre fenêtre sont retirés.
- **Client non connecté.** Un client qui n’a pas rejoint le serveur MCP de la fenêtre après 20 s est signalé
  ([détails](AGENT-MCP.md#client-qui-na-pas-rejoint-la-fenêtre)).
- **Pas de seconde fenêtre.** Depuis ce terminal, `siliconforge` refuse d’ouvrir une autre fenêtre sans
  `--new-window` ([détails](AGENT-MCP.md#une-seule-fenêtre)).
- **Une session par client.** Elle survit au rechargement de la page, au retour à l’onglet **Bench** (**Hide**) et au
  changement de client. **Open** rattache la session qui tourne et rejoue sa sortie récente.
- **Fermeture.** **Close client** termine le client et ses processus au premier plan. Le banc, la simulation et les
  scénarios restent utilisables ; **Restart** ouvre une nouvelle session après la sortie du client.
- **Saisie, taille, interruption.** Les touches vont au client telles quelles ; la taille suit celle du panneau ;
  `Ctrl+C` est transmis au programme au premier plan.
- **Écritures hors du projet.** Chaque client est lancé avec les réglages sous lesquels il demande votre accord
  ([détails](#écritures-hors-du-projet)).
- **Sécurité.** Un terminal est un shell avec les droits de l’utilisateur. WebFront ne l’autorise que sur une adresse
  de bouclage littérale (`127.x.y.z` ou `::1`) et pour les pages de l’origine de l’application ; avec `--address
  0.0.0.0` le panneau est désactivé. Toute page de cette origine accède au même terminal : le port reste local.

## Écritures hors du projet

SiliconForge n’enferme pas les processus : il lance chaque client avec ses propres réglages pour qu’il demande votre
accord avant d’agir hors du projet (#173). Le principe est le même sur les trois systèmes.

| Client | Réglages passés au lancement | Ce qui est demandé |
| --- | --- | --- |
| Claude Code | `--permission-mode manual` (`default` sur les versions qui ne le connaissent pas) et `--settings` qui active son bac à sable, ou le désactive quand il ne peut pas démarrer (voir plus bas) | toute modification de fichier ; une commande qui sort du bac à sable. Sans bac à sable (Windows, bac à sable qui ne démarre pas), les commandes |
| Codex | `--sandbox workspace-write --ask-for-approval on-request`, sans autre racine d’écriture | une écriture hors du projet et des temporaires |
| OpenCode | `OPENCODE_CONFIG_CONTENT` : `permission.bash` et `permission.external_directory` à `ask` | toute commande shell ; les outils de fichiers hors du projet |
| Mistral Vibe | `--approval-policy ask`, **et** le confinement du système comme le Shell, avec `~/.vibe` (`VIBE_HOME`) en plus | modifications, commandes, chemins hors du projet ; une écriture hors du projet échoue même si vous l’approuvez (#223) |
| **Shell** | confinement par le système (voir plus bas) ; aucun sous Windows | une écriture hors du projet échoue |

La fenêtre dit pour le client choisi ce qui s’applique, et avertit quand rien ne le fait : le shell sous Windows ou sur un noyau sans Landlock, une version dont
l’aide ne nomme pas ces options, un `OPENCODE_CONFIG_CONTENT` personnel qui n’est pas du JSON (il est alors laissé tel quel, sans les outils de la fenêtre ; sinon il est complété, et ce qu’il refuse reste refusé).

**Bac à sable de Claude Code (#229).** Sous Linux, il tourne dans `bwrap`, où son `apply-seccomp` crée des espaces de
noms imbriqués. Ubuntu 24.04 et suivants les refusent (`kernel.apparmor_restrict_unprivileged_userns=1`) : chaque
commande échouait avant de démarrer (`apply-seccomp: write /proc/self/setgroups … Permission denied`), puis l’agent
demandait à la relancer hors du bac à sable. À l’ouverture, la fenêtre essaie la même chose avec `unshare` sous
`bwrap`. En cas de refus, ou si `bwrap`, `socat` ou `unshare` manque, elle désactive ce bac à sable
(`"sandbox":{"enabled":false}`, qui l’emporte sur vos réglages personnels) et le dit : Claude Code demande alors avant
chaque commande qui n’est pas en lecture seule et que vous n’avez pas déjà autorisée. Le confiner par Landlock, comme
le Shell, a été écarté : il écrit dans `~/.claude`. Autoriser tous les sockets Unix dans son bac à sable
(`allowAllUnixSockets`) l’aurait fait démarrer, en ouvrant à ses commandes des services qui écrivent hors du projet.

**Shell confiné (#173).** Les écritures de l’onglet **Shell**, et de tout ce qu’il lance (processus enfants, lien
symbolique : c’est la cible qui est jugée), sont limitées par le système : Landlock sous Linux (noyau 6.2 et suivants),
Seatbelt sous macOS, rien sous Windows. Sont permis le projet, les répertoires temporaires (`/tmp`, `/var/tmp`, `$TMPDIR`), les
terminaux et les répertoires listés dans `SILICONFORGE_TERMINAL_WRITABLE` (séparés comme ceux de `PATH`, par exemple
`~/.cache`). Un `git commit` dans le projet marche ; un `npm install -g` ou l’enregistrement de `~/.bash_history` échoue,
ce que la variable corrige. Les lectures ne sont pas limitées, ni, sous Linux, les métadonnées d’un fichier extérieur (`chmod`, `chown`, dates, attributs étendus) : Landlock ne les couvre pas. `SILICONFORGE_TERMINAL_UNCONFINED=1`, dans l’environnement
de l’application, rend son shell à la personne. La fenêtre dit lequel des trois cas s’applique. Mistral Vibe, qui n’a pas de bac à sable, est confiné de la même façon, sauf si
`SILICONFORGE_TERMINAL_UNCONFINED` est défini ; les autres clients ne le sont pas : leur bac à sable et leurs demandes d’accord s’empilent mal avec elle.

**Refus d’OpenCode.** Les règles ajoutées passent après celles de vos fichiers de configuration (globaux, du projet),
qui ne sont pas lus : un `deny` sur le shell ou hors du projet écrit dans ces fichiers **devient une demande
d’accord** dans ce terminal. La fenêtre le dit. Elle signale
aussi un répertoire de projet situé à l’intérieur d’un dépôt Git (par exemple `build/` dans les sources de
SiliconForge).

**Limites.** La protection est celle du client, dans la version installée.

- Hormis ce cas d’OpenCode, ce que vous avez déjà autorisé (règles « toujours autoriser », racines ou commandes exclues du bac à sable, règles
  propres à un agent OpenCode) s’applique toujours.
- Vous pouvez changer de mode pendant une session.
- Les serveurs MCP et les *hooks* configurés dans un client ne passent pas par ces demandes.
- Le bac à sable borne les écritures, pas la lecture.
- Une confirmation porte sur la commande affichée : un script qu’elle lance fait ce qu’il contient.

**Qualification.** Le shell est testé pour de vrai, sur chaque système qui confine (`The system keeps the Shell from writing outside the project`, `tests/integration/TerminalTests.cpp`) : écriture dans le projet, chemin relatif, chemin absolu, lien symbolique, processus enfant, suppression, déplacement. Les autres tests vérifient les options passées à chaque client, non son comportement. La recette manuelle,
à faire après un changement de version : dans chaque client, demander d’écrire `../essai.txt` avec un outil de fichiers
puis avec une commande, et vérifier que l’accord est demandé. Elle n’a été faite que pour une commande de Claude Code
2.1.341 sans bac à sable (Linux, `claude -p`, 2026-12-09) : `echo no > ../essai.txt` a été refusé faute d’accord, et le
fichier n’a pas été écrit.

## Dans la page

`window.siliconForge.terminal` (voir [`ui/terminal.js`](../ui/terminal.js)) : `clients` (avec leur `guard`), `enabled`, `open(id,
restart)`, `hangUp()`, `show(visible)`, `state` (`{client, running, exitCode}`) et le `Terminal` xterm.js attaché.
Côté C++, `sf.terminal.clients` décrit les programmes et chaque session est le groupe de fonctions
`sf.terminal.<client>.*` de WebFront.

## Qualification

`ctest -R UI-Terminal$` (shell, dans la fenêtre native) vérifie : ouverture dans le répertoire du projet, saisie,
taille, `Ctrl+C`, reprise de la session, fermeture suivie d’un essai de banc, nouvelle session. Il tient lieu de client.

`ctest -R UI-TerminalClients` ouvre chaque client installé sur la machine et l’observe. Il n’exige que ce que le
terminal garantit (le client dessine, la fermeture le termine, le banc fonctionne ensuite) ; le reste dépend de la
version et de la connexion du client et est consigné ici. Il peut afficher une boîte de dialogue au premier lancement
(mise à jour, confiance dans le dossier).

Linux 7.0.0, x86-64, WebKitGTK, 2026-11-19 :

| Client | Version | Dessine | Saisie | Redimensionnement | `Ctrl+C` | Fermeture, banc |
| --- | --- | --- | --- | --- | --- | --- |
| Claude Code | 2.1.328 | oui | oui | oui | quitte au second | oui |
| Codex | 0.170.0 | oui | oui | oui | quitte au second | oui |
| OpenCode | 1.18.14 | oui | oui | oui | quitte au second | oui |
| Mistral Vibe | 3.1.2 | oui | non observée¹ | oui | quitte au premier | oui |

¹ Au premier lancement, Vibe affiche une boîte « Update now / Continue with current version » qui n’affiche pas le
texte tapé ; la sélection se fait aux flèches et à Entrée, qui n’ont pas été essayées.

macOS 27.2.1, arm64, WKWebView, 2026-11-19 :

| Client | Version | Dessine | Saisie | Redimensionnement | `Ctrl+C` | Fermeture, banc |
| --- | --- | --- | --- | --- | --- | --- |
| Claude Code | 2.1.328 | oui | oui | oui | quitte au second | oui |
| Codex | 0.170.0 | oui | oui | oui | quitte au second | oui |
| OpenCode | 1.18.30 | oui | non observée² | oui | quitte au second | oui |
| Mistral Vibe | 1.3.2 | oui | oui | oui | quitte au second | oui |

² OpenCode affichait une boîte « Update Available » qui absorbe le texte tapé, comme Vibe sous Linux¹.

`UI-Terminal` (le shell dans la fenêtre WKWebView) passe : répertoire du projet, saisie, taille, `Ctrl+C`, reprise de
la session, fermeture suivie d’un essai de banc, nouvelle session. Sous macOS seuls `UI-Terminal` et
`UI-TerminalClients` sont raccordés à WKWebView ; la fenêtre exige la session graphique de l’utilisateur.

Windows 11 10.0.22631, x86-64, WebView2 157.0.4341.60 (ConPTY, `cmd.exe`), 2026-11-19 :

| Client | Version | Dessine | Saisie | Redimensionnement | `Ctrl+C` | Fermeture, banc |
| --- | --- | --- | --- | --- | --- | --- |
| Claude Code | 2.1.328 | oui | non observée³ | oui | quitte au second | oui |
| Codex | 0.170.0 | oui | oui | oui | quitte au second | oui |
| OpenCode | — | non installé | — | — | — | — |
| Mistral Vibe | — | non installé | — | — | — | — |

³ Le dossier de la construction n’était pas encore approuvé : Claude Code affichait « Is this a project you created or
one you trust? » (« No, exit » par défaut), qui n’affiche pas le texte tapé. Le dossier n’a pas été approuvé ; le
`Ctrl+C` a donc quitté la boîte de dialogue, pas l’interface principale.

`UI-Terminal` passe sous Windows (9 cas sur 9) avec `cmd.exe` : répertoire du projet, saisie, taille (relevée par
`$Host.UI.RawUI.WindowSize`, la sortie de `mode con` dépendant de la langue de Windows), `Ctrl+C` (une commande `ping`
interrompue), reprise de la session, fermeture suivie d’un essai de banc, nouvelle session. Comme sous macOS, seuls
`UI-Terminal` et `UI-TerminalClients` sont raccordés à WebView2 ; la fenêtre exige la session graphique de
l’utilisateur. La CI Windows les exclut (`-LE ui`) : ils se lancent à la main.

| Plateforme | État |
| --- | --- |
| Linux | qualifié ci-dessus |
| macOS | qualifié ci-dessus |
| Windows (ConPTY) | qualifié ci-dessus ; OpenCode et Vibe n’y sont pas installés, Claude Code attend l’approbation du dossier |

Pour qualifier une plateforme : construire avec le moteur natif, installer les clients, lancer `ctest -R UI-Terminal`
puis ajouter la ligne au tableau. Le test des clients affiche ses observations dans l’échec de l’attente
`qualification <client> {...}` lorsqu’on remplace son `console.log` par une assertion ; `console.log` n’est pas
repris par le rapport Jasmine.
