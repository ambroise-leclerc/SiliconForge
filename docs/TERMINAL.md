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
- **Écritures.** Les écritures sont confinées sous macOS et Linux ([détails](#écritures-confinées)).
- **Sécurité.** Un terminal est un shell avec les droits de l’utilisateur. WebFront ne l’autorise que sur une adresse
  de bouclage littérale (`127.x.y.z` ou `::1`) et pour les pages de l’origine de l’application ; avec `--address
  0.0.0.0` le panneau est désactivé. Toute page de cette origine accède au même terminal : le port reste local.

## Écritures confinées

Les programmes du terminal ne peuvent créer, modifier ou supprimer de fichier que dans certains emplacements (#173) :

| Session | Moyen | Emplacements ouverts en écriture |
| --- | --- | --- |
| **Shell** | système | répertoire du projet, répertoires temporaires (`/tmp`, `/var/tmp`, `TMPDIR`, `/var/folders` sous macOS), `/dev` |
| Claude Code | système | les mêmes, et `~/.claude`, `~/.claude.json*`, `~/.cache/claude`, `~/.local/state/claude`, `~/Library/Caches/claude-cli-nodejs` (macOS) |
| OpenCode | système | les mêmes que le shell, et le dossier `opencode` de `~/.config`, `~/.local/share`, `~/.local/state`, `~/.cache` |
| Mistral Vibe | système | les mêmes que le shell, et `~/.vibe` |
| Codex | son propre bac à sable | `--sandbox workspace-write --ask-for-approval on-request`, sans autre racine d’écriture |

`CLAUDE_CONFIG_DIR`, `CODEX_HOME`, `VIBE_HOME` et les variables `XDG_*_HOME` déplacent ces emplacements. Un emplacement
qui contiendrait `HOME` n’est jamais ouvert.

Le confinement « système » est Seatbelt (`sandbox-exec`) sous macOS et Landlock sous Linux (6.2 ou plus récent). Le
terminal lance `siliconforge confine … -- programme`, qui se confine puis devient le programme : les processus qu’il
démarre le restent, et un lien symbolique ne mène pas ailleurs. Si le confinement ne peut pas être appliqué, le
lanceur refuse de démarrer le programme. Sous macOS, les Apple events, `open` et la création de tâches `launchd` sont
aussi refusés, car ils feraient exécuter une commande hors du confinement.

Codex confine lui-même les commandes de son modèle avec les mêmes moyens, qui ne s’empilent pas : il n’est pas lancé
sous celui de SiliconForge, et il vous demande votre accord avant d’écrire hors du projet.

La fenêtre indique pour le client choisi ce qui le borne. Elle avertit quand rien ne le fait : **Windows** (pas encore
de confinement), noyau Linux sans Landlock suffisant, application elle-même dans un bac à sable, répertoire de projet
qui contient `HOME`, version de Codex sans ces options, ou `--unconfined`. Elle signale aussi un répertoire de projet
situé à l’intérieur d’un dépôt Git (par exemple `build/` dans les sources de SiliconForge).

**Écrire ailleurs.** Il n’y a pas de demande d’accord au cas par cas hors Codex : fermez la fenêtre et rouvrez-la avec
`siliconforge --unconfined`, ou faites l’écriture depuis un terminal à vous. La page ne peut pas lever le confinement.

**Ce qui n’est pas confiné.**

- La lecture et le réseau : un client lit ce que vous lisez et peut l’envoyer.
- Ce qu’un processus déjà lancé fait à sa demande : un démon Docker, un serveur tmux, `ssh` vers la machine, un
  service local.
- Les réglages des clients eux-mêmes, qu’ils doivent écrire : un agent peut y ajouter un *hook* ou un serveur MCP qui
  s’exécutera sans confinement quand vous lancerez ce client ailleurs.
- Avec Codex, ce qui n’est pas une commande ou une modification demandée par son modèle (serveurs MCP, *hooks*), et
  les changements de mode que vous faites dans sa session.
- Un lien physique, présent dans le projet avant la session, vers un fichier extérieur.

**Conséquences connues.** Les caches hors du projet (`npm`, `pip`, historique du shell) ne s’écrivent pas depuis ce
terminal ; la mise à jour automatique d’un client échoue ; sous macOS, un client ne peut pas ouvrir le navigateur pour
une connexion (connectez-le d’abord depuis votre terminal). Sous Linux, Landlock n’ouvre que
des répertoires et des fichiers existants : Claude Code ne peut ni créer `~/.claude.json` ni le remplacer par un
fichier écrit à côté, et une connexion ou des réglages peuvent ne pas être conservés. Ouvrir `HOME` annulerait le
confinement ; la fenêtre le dit, et propose de définir `CLAUDE_CONFIG_DIR` (un répertoire à lui, ouvert en écriture)
avant de lancer SiliconForge, ou `--unconfined`.

`ctest -R TerminalConfinement` vérifie le confinement par un shell sur macOS et Linux, et le refus du lanceur sous
Windows ; `UI-Terminal` le vérifie dans la fenêtre.

## Dans la page

`window.siliconForge.terminal` (voir [`ui/terminal.js`](../ui/terminal.js)) : `clients` (avec leur `confinement`), `enabled`, `open(id,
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
