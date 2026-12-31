# ADR 0015 — L’interface : environnements, registre de panneaux, état par sujets

- Statut : proposée
- Date : 2026-12-28
- Épiques : [#295](https://github.com/ambroise-leclerc/SiliconForge/issues/295) (socle, stories #307 à #311),
  [#296](https://github.com/ambroise-leclerc/SiliconForge/issues/296) (environnements, stories #312 à #315),
  [#300](https://github.com/ambroise-leclerc/SiliconForge/issues/300) (interface FPGA)

## Contexte

Avec les FPGA ([ADR 0014](0014-cibles-programmables-et-fpga.md)), la fenêtre ne montre plus toujours la même chose :
un projet de microcontrôleur a un firmware, des registres et un désassembleur ; un projet FPGA a des sources HDL, un
rapport de synthèse et des signaux internes. D’autres environnements suivront (RISC-V).

L’interface actuelle, relue dans les sources :

- **Une racine qui fait tout.** `ui/siliconforge.js` (1 478 lignes) construit chaque module à la main. Il n’y a pas de
  registre de panneaux : un onglet de plus touche `index.html`, `platform.js`, la table `known` de `views.js`,
  `menu.js`, `sideTabs`, la feuille de style et les titres de `circuit-files.js`.
- **Des globales et un ordre de chargement.** 47 balises de script classiques, environ 25 noms `window.SiliconForge*`.
  Deux `import()` dynamiques existent déjà : les modules ES fonctionnent dans la page embarquée.
- **Une trame, onze consommateurs.** L’état complet arrive en JSON toutes les 33 ms ; `render()` appelle tout le
  monde, de façon synchrone, visible ou non. Les registres sont reconstruits en `innerHTML` même repliés.
- **Deux sources de vérité.** Le menu natif clique des boutons du DOM ; l’aide des raccourcis recopie ce que font
  neuf écouteurs `keydown`.
- **Pas d’accueil.** L’application s’ouvre sur le circuit courant ; « New » crée un circuit ; le microcontrôleur se
  choisit dans une liste d’identifiants.
- **Des hypothèses AVR dans la page** : `D13`, `R\d+`, `SREG`, « USART0 », un boîtier à deux rangées.
- **Un style sans échelle** : pas de jetons d’espacement, de rayons ni de plans ; aucune requête de conteneur alors
  que les panneaux se redimensionnent et se détachent.
- **Aucune mesure du rendu** : les benchmarks du dépôt sont en C++.

WebFront 1.7 fournit `webfront::Stream` et `@webfront/store`, que l’application n’emploie pas encore.

## Décision

### 1. Un environnement est un descripteur

```js
environments.register({
    id: "fpga-gowin",
    title: "FPGA",
    panels: ["board", "pinout", "sources", "synthesis", "waveforms", "terminal", "bench"],
    commands: ["build", "design.load", "waveforms.export"],
    examples: (example) => example.environment === "fpga",
    fileTypes: {".v": "verilog", ".sv": "verilog", ".vhd": "vhdl", ".json": "design"},
});
```

`mcu-avr` est la première instance et reproduit la fenêtre actuelle. La trame d’état porte `environment`, donné par le
manifeste du projet. Changer de projet recompose la fenêtre sans la recharger ; la disposition est mémorisée par
environnement.

Réalisé par #313 dans `ui/environments.js`, avec ces écarts :

- L’identifiant est celui que porte la trame d’état, `mcu` et `fpga` (`riscv` est enregistré comme à venir), et non
  `mcu-avr` et `fpga-gowin` : la fenêtre ne distingue pas encore deux familles d’un même environnement.
- Le descripteur dit ce que la puce reçoit (`program` : un firmware ou un design, ses extensions, ses dialogues), le nom
  de la section de ce qu’elle contient (`holds`), les parties et les commandes que la fenêtre a pour lui (`parts`,
  `commands`), ses exemples, ce qu’est un fichier JSON déposé (`json`) et d’où part un projet (`starters`). Les
  panneaux et les commandes restent déclarés dans le registre (`ui/registry.js`) : l’environnement dit seulement
  lesquels il n’a pas.
- La disposition gardée par environnement est la vue de la plaque, les sections repliées, l’onglet de la colonne
  latérale et les appareils du banc. Les tailles des panneaux et l’arrangement restent ceux de la fenêtre.

### 2. Un registre de panneaux et de commandes

```js
panels.register({id, title, region, mount, unmount, detachable, holds});
commands.register({id, title, group, shortcut, enabled, run});
```

- Du registre de panneaux découlent les onglets, les fenêtres détachées, leurs titres et la restauration de la
  disposition. `mount` n’est appelé qu’au premier affichage : le code d’un panneau se charge alors.
- Du registre de commandes découlent le menu natif, les menus contextuels, la palette `>`, l’aide des raccourcis et
  l’unique écouteur clavier.
- Les régions restent celles d’aujourd’hui (carte, instruments, colonne latérale) : pas d’ancrage libre des panneaux,
  que personne n’a demandé.

### 3. L’état par sujets

- L’état est découpé en sujets : statut, broches, composants, processeur, série, diagnostics, design.
- Une vue s’abonne à un sujet. Elle n’est appelée que si le sujet a changé **et** qu’elle est visible, au plus une
  fois par image (`requestAnimationFrame`).
- Côté C++, `pushState` ne renvoie que les sujets qui ont changé. Le flux série quitte la trame pour un
  `webfront::Stream`, ce qui lève l’obstacle à une trame partagée entre clients.
- `@webfront/store` est adopté si la mesure le justifie ; sinon la raison est ajoutée ici.
- `window.siliconForge.state` reste l’état complet, lisible par les specs.

Une spec, `UI-RenderCost`, mesure le temps de traitement d’une trame avant tout changement, puis à chaque étape. Ses
chiffres vont dans `docs/benchmarks/`.

Réalisé par #309, dans la mesure que les chiffres justifient (`docs/benchmarks/ui-render-cost.json`) :

- **Fait.** Une vue de la plaque (Breadboard, Pinout) n’est dessinée que lorsqu’elle est montrée, et se remet à jour
  avec la trame du moment quand on y revient. La liste des broches et les registres du CPU restent à jour, même
  masqués, mais n’écrivent dans la page que ce qui diffère de ce qu’ils montrent. Le coût d’une trame passe de 0,95 à
  1,20 ms à 0,34 à 0,56 ms de script, sur 33 ms.
- **Pas fait : la trame découpée côté C++.** Une trame fait 3 800 caractères et sa lecture coûte 0,05 ms à la page.
  N’envoyer que ce qui a changé retirerait une partie de ces 0,05 ms et demanderait de garder, pour chaque page, ce
  qui lui a été envoyé, et de refaire les tests du pont qui lisent des trames entières.
- **Pas fait : le flux série par `webfront::Stream`, ni `@webfront/store`.** La sortie série coûte 0,005 ms par trame, et
  un magasin d’abonnements remplacerait onze appels de fonction dont le plus cher est la vue affichée : la mesure ne
  les justifie pas. À reprendre si une puce de plusieurs centaines de broches ou une page lente le demande.
- **`requestAnimationFrame`** : non introduit. Les trames arrivent à 30 par seconde, sous la cadence d’affichage.

### 4. Des modules ES

Les fichiers de `ui/` deviennent des modules importés depuis une racine. Les globales disparaissent, sauf
`window.siliconForge`, qui reste l’API d’automatisation. Les aides recopiées (fabrique d’éléments, annonces, boîtes de
dialogue, `until` des specs) n’existent plus qu’une fois. Toujours aucune étape de construction ni dépendance Node.

Réalisé par #310, en plusieurs pas :

- **Fait : les fichiers de `ui/` sont des modules.** `index.html` charge `siliconforge.js` en module, qui importe les
  autres ; ce qu’un fichier offre est ce qu’il exporte (`createEditor`, `Prefs`, `Environments`…), et ce dont il dépend
  se lit dans ses imports. Les 28 globales `window.SiliconForge*` de la page n’existent plus. Les bibliothèques
  embarquées (xterm, Prism) et `WebFront.js` restent des scripts classiques, chargés avant.
- **Gardé : `window.SiliconForge`**, avec `components`, `boards`, `breadboardDrawing` et `supports`. C’est le contrat
  des dessins de composants et de cartes (`components/<type>/render.js`, `boards/<id>/render.js`), chargés par leur
  nom quand un circuit en a besoin, et qui s’enregistrent par `SiliconForge.components.define`. En faire des modules
  changerait le contrat de 43 fichiers, et de ceux qu’un projet ajoute.
- **Pour les specs**, `window.siliconForge.modules` donne ce qu’elles lisaient dans des globales : `Prefs`,
  `PaletteSearch`, `Camera`, `Architectures`, `Avr`.
- **Fait : les aides communes** (`ui/dom.js`). La fabrique d’éléments `h` existait en trois copies, `make` en quatre,
  la région lue par les lecteurs d’écran en cinq, et le dialogue qui rend la valeur de son bouton en deux : chacune
  n’existe plus qu’une fois (`h`, `make`, `liveRegion`, `answerOf`). Les fabriques qui posent leur élément dans un
  parent (`ui/inspector.js`, les dessins SVG) restent où elles sont : elles ne font pas la même chose.
- **Fait en partie : `ui/siliconforge.js` découpé.** Cinq parties à l’interface étroite ont leur fichier, et disent
  dans leurs paramètres ce qu’elles demandent à la page : la vue des broches et la lampe de la carte
  (`ui/pins-view.js`), la section CPU ou Design (`ui/cpu-view.js`), les réglages gardés avec la session
  (`ui/session-settings.js`), les sections repliables (`ui/sections.js`) et les onglets de la colonne latérale
  (`ui/side-tabs.js`). La racine passe de 1 889 à 1 513 lignes. Y restent la composition, l’API d’automatisation, les
  commandes et le protocole entre fenêtres : ce dernier touche une quinzaine de variables de la page, et le sortir
  demanderait d’abord de leur donner un modèle commun.
- **Fait : l’aide des specs** (`tests/ui/support.js`, #308). `until` était recopié dans 58 specs ; 46 prennent
  celui de `specSupport`, chargé avant chaque spec. Les douze autres gardent une attente qui fait autre chose (sans
  limite de temps, ou avec un message qui dit où étaient le focus et la sélection).
- **Fait, dans la mesure que les chiffres justifient : le chargement à la demande.** `UI-Startup` mesure le démarrage
  (`docs/benchmarks/ui-startup.json`) : la page est pilotable en 0,2 s et dessine sa première trame à 0,25 s, avec des
  scripts classiques comme avec des modules ; l’écart entre les deux est plus petit que celui d’un démarrage au
  suivant. xterm et Prism, 20 scripts et 354 ko pour deux onglets qui ne sont pas montrés à l’ouverture, ne sont plus
  chargés qu’à la première session du Terminal et au premier fichier des Sources (`ui/vendor.js`).
- **Pas fait : charger les modules d’un panneau à son premier affichage.** Ceux des panneaux non montrés au départ
  (`terminal.js`, `editor.js`, `debug.js`, `avr-disasm.js`) pèsent 82 ko en 4 fichiers, un quart de ce que retirent
  xterm et Prism, dont l’effet sur le temps de démarrage n’est déjà pas mesurable. Les charger à la demande rendrait
  asynchrone la composition de la page et l’API d’automatisation (`siliconForge.editor`, `siliconForge.terminal`) pour
  un gain qu’on ne verrait pas. À reprendre si la page grossit, ou si une cible lente le demande.

### 5. L’accueil et le choix de l’environnement

« Nouveau projet », et le lancement sans projet, proposent trois temps, en cartes illustrées :

1. l’environnement : microcontrôleur, FPGA, et ceux à venir montrés comme tels ;
2. la puce ou la carte, avec un nom lisible, son boîtier, sa tension et ses ressources ;
3. le point de départ : support nu, circuit de départ ou exemple, dessiné dans sa carte.

Les projets récents sont sur le même écran. Tout se fait au clavier.

Réalisé par #312, dans la carte New du menu Project :

![La carte New : ce qui a été ouvert récemment, l’environnement, la puce, le point de départ, le support](../images/new-project.png)

- Les deux premiers temps sont des tuiles (l’environnement, puis ses puces avec boîtier, broches et horloge).
- Le point de départ est « An empty board », que la carte crée avec le support et la longueur choisis, ou « An
  example », qui ouvre la galerie des exemples sur ceux de l’environnement choisi : c’est elle qui dessine chaque
  circuit dans sa carte. Les circuits de départ restent proposés sur la plaque vide, une fois le circuit créé : ils
  s’appliquent à un circuit qui existe.
- « Recent » propose de nouveau, d’un clic, les six derniers circuits et exemples ouverts ; ce qui n’existe plus
  n’est pas proposé. Ils sont gardés avec les préférences de la fenêtre (`siliconforge.recent`), un circuit de
  projet avec le dossier de son projet : le même chemin dans un autre projet est un autre circuit.
- **L’écran d’accueil** (`ui/welcome.js`) s’ouvre au lancement quand la ligne de commande ne nomme ni circuit, ni
  firmware, ni puce. Il propose les environnements (chacun mène à la carte New sur ses puces), deux exemples de chaque
  environnement dessinés sur leur plaque, et ce qui a été ouvert récemment. Le circuit de démonstration est déjà dessous :
  « Continue to the board » ou Échap suffisent. Une case le supprime des lancements suivants, `--no-welcome` d’un seul ;
  le menu Project le rouvre. L’application ne le demande qu’à sa première page (`sf.welcome`) : une page rechargée
  retrouve le travail en cours. Il se retire de lui-même quand autre chose est chargé, par l’agent par exemple.

  ![L’écran d’accueil : les environnements, quatre exemples dessinés](../images/welcome.png)
- **Écart** : la tension d’une puce n’est pas sur sa tuile.

### 6. Ce qui dépend de la puce vient de la puce

- Le brochage dessine le boîtier réel (deux rangées, quatre côtés), avec ses broches d’alimentation et ses banques.
- Les vues d’un processeur (registres, désassembleur, pile) sont fournies par architecture ; sans processeur, elles
  n’existent pas dans la fenêtre.
- La LED de carte et les ports série sont nommés par la description, plus par la page.

Réalisé par #315 :

- `ui/architectures.js` tient un fournisseur par architecture ; celui de l’AVR est enregistré par `ui/avr-disasm.js`. Il
  dit quels registres sont généraux, quels sont les drapeaux, comment désassembler, ce qu’est un appel et comment lire
  la pile. La section CPU et la vue Debug ne nomment plus ni `SREG` ni `R0`. Une architecture sans fournisseur montre
  ses registres comme la trame les donne, sans drapeaux, sans listing ni pile d’appels.
- La LED de carte vient de la description de la puce (`package.led` : le port et le nom). Une puce qui n’en nomme pas
  n’a pas de témoin : c’est le cas de l’ATmega2560, dont la carte a sa propre LED, et de l’ATtiny424.
- Sans processeur, les drapeaux et la vue Debug ne sont pas dans la fenêtre : ce sont des parties de l’environnement
  `mcu` (`ui/environments.js`). La section elle-même reste, sous le nom « Design », pour ce que le design contient.
- Reste : le désassembleur de l’AVR est chargé pour toute puce (9 ko ; voir la mesure du démarrage au §4). Les témoins
  `TX` et `RX` sont ceux de l’environnement, pas d’un port série que la description nommerait.

### 7. L’interface FPGA

- **Éditeur** : coloration VHDL et Verilog, numéros de ligne, marqueurs des diagnostics de code. L’éditeur reste la
  zone de texte actuelle, augmentée d’une gouttière.
- **Synthèse** : un panneau sur le modèle de Bench — verdict, ressources utilisées sur celles de la puce, messages
  menant à la ligne.
- **Chronogrammes** : l’axe du temps, les curseurs, le déclenchement et la peinture sont extraits de
  `ui/instruments.js` en un cœur que partagent l’analyseur logique et un visualiseur de signaux (bus, hiérarchie,
  bases d’affichage, recherche, défilement des voies).

### 8. Un système visuel

Jetons d’espacement, de rayons, de plans, d’élévation et de mouvement ; requêtes de conteneur pour les panneaux ;
listes cohérentes à la place des sélecteurs natifs. L’ambre reste réservé à l’action principale. La fenêtre native est
le cas nominal : les conventions sont celles d’une application de bureau, l’affichage web une option. Thème clair,
thème sombre, couleurs forcées et mouvement réduit sont vérifiés à chaque étape.

Réalisé par #311 :

- **Jetons.** `ui/style.css` nomme ses rayons (`--radius-*`), ses plans (`--plane-*`), ses élévations
  (`--elevation-*`), ses durées et courbes (`--motion-*`, `--ease-*`) et ses espaces (`--space-*`) ; 408 littéraux
  qui les répétaient sont remplacés. Neuf états de la fenêtre ont été photographiés avant et après, dans les deux
  thèmes : la plaque, le brochage, les broches et le CPU sont identiques au pixel ; les autres ne diffèrent que là où
  deux captures de référence diffèrent déjà entre elles (le dock de la plaque). Neuf rayons ont été ramenés sur
  l’échelle (3 px vers 4, 5 vers 6, 9 vers une pilule). Un
  `z-index` inférieur à 10 reste un ordre entre les parties d’un même composant ; les espaces qui ne sont pas un pas de
  l’échelle (3, 5, 14 px…) restent des littéraux.
- **Conteneurs.** La plaque et la section CPU sont des conteneurs : la place du dock et de la pastille d’une sélection
  suit la largeur de la plaque, les colonnes des registres celle de la section, et non plus la largeur de la fenêtre.
  Le tiroir de l’inspecteur sous la plaque reste lié à la fenêtre : il lui faut la place d’une fenêtre sur une colonne,
  qui défile (essayé sur la largeur de la plaque : la plaque d’une fenêtre de 1024 par 640 n’avait plus de hauteur).
- **Listes.** Le sélecteur natif des puces du menu Project est une liste par environnement, chaque puce avec son
  boîtier et ses broches ; le sélecteur reste, masqué, le modèle.

  ![Le menu Project avant et après : le sélecteur natif des puces, puis la liste par environnement](../images/project-menu-chips.png)
- **Reste.** Les autres sélecteurs natifs (vitesse, déclenchement, décodeur, scénario, carte, client) sont des
  sélecteurs de valeurs dans des barres d’outils, laissés tels quels. Les couleurs forcées ne sont vérifiées que par la
  CI (`UI-ForcedColors`).

## Conséquences

- Les trois premières décisions ne changent rien de visible : les 58 specs existantes les protègent, et elles peuvent
  être livrées avant le moteur FPGA.
- Un environnement de plus est une déclaration et ses panneaux, plus une modification de la racine.
- Les textes de l’interface restent en anglais, sans mécanisme de traduction : hors de cet ADR.
- `docs/EDITOR.md` dit encore qu’une fenêtre d’éditeur séparée est impossible : à corriger avec la story des
  panneaux.

## Alternatives écartées

- **Adopter un cadriciel (React, Vue, Svelte, Lit).** Il apporterait le rendu réactif, mais aussi une étape de
  construction et Node, que le dépôt a choisi de ne pas avoir, et une réécriture des 13 000 lignes d’un coup. Le gain
  visé (ne rendre que ce qui change et se voit) s’obtient par les sujets.
- **Un éditeur de code complet (CodeMirror, Monaco).** Apporterait complétion et pliage, au prix d’une grosse
  dépendance embarquée. La gouttière et les marqueurs suffisent à lire une erreur de synthèse ; à reconsidérer si
  l’édition HDL devient le cœur de l’usage.
- **Deux applications, une par environnement.** Le circuit, les instruments, le banc, le terminal et l’agent sont
  communs : c’est la plus grande part de la fenêtre.
- **Ancrage libre des panneaux.** Coûteux, et sans demande ; les arrangements et les fenêtres détachées couvrent le
  besoin.
