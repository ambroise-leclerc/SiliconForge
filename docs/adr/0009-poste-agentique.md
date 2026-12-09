# ADR 0009 — Réunir terminal d’agent et revue des sources

- Statut : proposée
- Date : 2026-11-18

## Contexte et état de l’art

Les quatre agents visés proposent déjà une interface terminal. OpenCode démarre dans le répertoire du projet. Codex, Mistral Vibe et Claude Code distribuent également leur propre client. Cette interface commune permet de conserver les commandes, les raccourcis et la configuration habituels de chaque utilisateur. [OpenCode](https://opencode.ai/docs/cli/tui/) · [Codex CLI](https://github.com/openai/codex) · [Mistral Vibe](https://github.com/mistralai/mistral-vibe) · [Claude Code](https://code.claude.com/docs/en/overview)

## Décision

1. Le terminal intégré lance le client installé par l’utilisateur dans le répertoire du projet. Un pseudo-terminal natif (PTY sur Unix, ConPTY sur Windows) transmet saisie, redimensionnement et interruption. Le client gère sa connexion au fournisseur. La vue du banc demeure utilisable après la fermeture du client.
2. Une fenêtre distincte ouvre les fichiers du même répertoire, affiche les différences Git et permet de modifier et sauvegarder le code. Une modification externe recharge un fichier propre. Si le tampon contient des modifications locales, l’éditeur présente les deux versions avant toute écriture.
3. L’agent accède au banc par une commande locale scriptable. L’éditeur et le terminal peuvent donc évoluer indépendamment du moteur de simulation.

## Alternatives et conséquences

Intégrer séparément quatre SDK donnerait accès à des événements de conversation structurés, au prix de quatre intégrations à maintenir. Le terminal impose en échange de qualifier le rendu interactif sur macOS, Linux et Windows. Un terminal externe reste pratique en développement mais disperse code, session et mesures entre plusieurs fenêtres indépendantes.

La qualification couvrira le lancement des quatre clients, la saisie interactive, le redimensionnement, l’interruption et la relecture d’un changement concurrent sans perte de texte.

## Écritures hors du projet (#173, 2026-12-03)

Des agents lancés depuis `build/` ont écrit dans les sources de SiliconForge : le répertoire du projet n’était que le
répertoire de démarrage. Décision :

1. Chaque client est lancé avec ses propres réglages pour qu’il demande l’accord de la personne avant d’agir hors du
   projet ([détails et limites](../TERMINAL.md#écritures-hors-du-projet)).
2. Ce qui n’est pas protégé, dont l’onglet **Shell**, est dit dans la fenêtre.

Alternative écartée : enfermer les processus par le système (Seatbelt, Landlock). Elle ne dépendait pas des clients,
mais n’était pas homogène (rien sous Windows), refusait au lieu de demander, ne s’empilait pas avec le bac à sable de
Codex et empêchait Claude Code d’enregistrer sa configuration sous Linux.

Conséquence : la protection dépend de la version et des réglages de chaque client ; elle n’est pas une barrière contre
un programme déterminé.

### Complément : le confinement de l’onglet Shell (#173, 2026-12-09)

Les raisons d’écarter le confinement par le système valaient pour les clients (leur propre bac à sable, leur
configuration à enregistrer). Elles ne valent pas pour l’onglet **Shell**, que rien ne protégeait et dont le critère de
#173 demandait un test. Décision : le shell est lancé confiné par le système, là où il sait le faire :

- **Linux** : Landlock (noyau 5.13 et suivants). `siliconforge --confine-exec <projet> -- <programme>` limite ses propres
  écritures puis devient le programme ; il ne le lance jamais sans la limite.
- **macOS** : Seatbelt (`sandbox-exec`) avec un profil qui refuse toute écriture hors des répertoires permis.
- **Windows** : rien ; la fenêtre le dit.

Écritures permises : le projet, les répertoires temporaires, les terminaux et `/dev/null`, et les répertoires de
`SILICONFORGE_TERMINAL_WRITABLE`. Les lectures et l’exécution ne sont pas limitées. `SILICONFORGE_TERMINAL_UNCONFINED=1`
rend son shell à la personne, et la fenêtre le dit. Les clients restent sous leurs propres réglages (décision 1) : le
confinement du shell ne s’empile pas sur leur bac à sable.
