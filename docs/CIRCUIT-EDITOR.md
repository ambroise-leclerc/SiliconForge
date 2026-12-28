# Éditeur de circuit

L’éditeur de circuit est la vue Breadboard devenue éditable : on y pose, câble, règle et enregistre un montage sans
écrire de JSON. Il est construit par l’épique [#116](https://github.com/ambroise-leclerc/SiliconForge/issues/116).

Ce document est la référence de ses stories. Il réunit la **charte de design et d’interaction**, que toute interface
de l’éditeur respecte, et un résumé de son **architecture**, décidée dans
l’[ADR 0013](adr/0013-editeur-de-circuit.md). Chaque story le complète avec ce qu’elle livre ; le guide d’utilisation
est plus bas, dans « Guide d’utilisation ». Le format des fichiers reste décrit dans [CIRCUITS.md](CIRCUITS.md).

## Charte de design et d’interaction

Cette charte s’applique à toutes les stories de l’épique. Elle fixe ce qui ne doit pas être réinventé story par story. En cas de doute sur un détail d’interface, elle prime ; si elle ne tranche pas, choisir la solution la plus sobre et la décrire dans la PR.

### Principes

1. **Le montage est la vedette.** Aucun panneau permanent ne rogne la plaque. Les outils sont des éléments flottants posés sur le canevas, qui s’effacent quand on n’en a pas besoin. Aucune fenêtre modale pour un geste courant.
2. **Manipulation directe.** On agit sur l’objet lui-même, pas sur un formulaire qui le décrit. Le retour visuel arrive dans l’image qui suit le geste (moins de 16 ms pendant un glisser, moins de 100 ms après un relâchement).
3. **Toujours vivant.** L’émulation ne s’arrête pas pendant l’édition. Une LED s’allume à l’instant où le dernier fil ferme le circuit.
4. **Rien d’irréversible.** Tout s’annule. Jamais de « Êtes-vous sûr ? » : on exécute, et un message discret propose **Undo**.
5. **Le C++ décide, la page anticipe.** La page prédit la validité d’un geste pour guider la main (trous verts ou rouges), puis envoie l’opération. Le verdict du C++ fait foi. Un refus ramène l’objet à sa place avec une animation et dit pourquoi, à l’endroit du geste.
6. **Tout au clavier.** Chaque geste à la souris a un équivalent au clavier, et chaque élément interactif a un état de focus visible.

### Disposition

```
┌ vue Breadboard ────────────────────────────────────────────────┐
│ [outils]                                    [annuler][rétablir] │
│                                                    ┌──────────┐ │
│                 plaque / carte                     │inspecteur│ │
│                                                    └──────────┘ │
│ (aide contextuelle)      [ dock des courants ]        [ zoom ]  │
└─────────────────────────────────────────────────────────────────┘
```

**Hauteur de la plaque.** Les instruments ont la hauteur de l’analyseur logique (340 px, au plus la moitié de la zone de travail), quel que soit l’appareil affiché ; la vue Breadboard prend tout le reste et jamais moins de 320 px (`grid-template-rows: minmax(320px, 1fr) minmax(0, min(340px, 50%))` de `.workspace`). Un circuit large (200 composants sur 400 colonnes) ne l’aplatit plus, les cartes de départ d’une plaque nue flottent au-dessus d’elle (elles défilent dans la vue si elle est trop basse) au lieu de la repousser, et les instruments défilent au besoin : ni eux ni la colonne latérale ne sortent de la fenêtre. La carte *Save* ne recouvre pas les onglets Bench, Terminal et Sources ; sous 1 200 px la barre du haut abandonne le nom du produit et celui du firmware pour tenir sur une ligne (le compte de cycles et la cadence sont dans la barre d’état). `UI-CircuitEditorLayout` le vérifie à 1110x750, 1280x960, 1024x640 et 1366x768, avec 20 composants, 200 composants (dont 20 sélectionnés) et une plaque nue.

- **Outils** (en haut à gauche) : Select `V`, Wire `W`, Hand `H`. Un seul actif, celui par défaut est Select.
- **Dock** (en bas au centre) : les composants courants et le bouton du catalogue. Le dock et le zoom ont une bande de 60 px sous la plaque : ajusté, le montage est entier au-dessus d’eux.
- **Inspecteur** (au bord droit) : n’apparaît que s’il y a une sélection.
- **Aide contextuelle** (dans la barre d’état de la fenêtre, à gauche) : une ligne, qui dit ce que fait le prochain clic (« Click a hole to start a wire · Esc to cancel »).
- **Zoom** (en bas à droite).
- Sous 720 px de large, le dock défile horizontalement et l’inspecteur devient un tiroir en bas.

### Jetons visuels

Réutiliser les variables de `ui/style.css` (`--bg`, `--panel`, `--panel-raised`, `--panel-edge`, `--text`, `--muted`, `--accent`, `--ok`, `--error`, `--info`). Ajouter, dans les deux thèmes, uniquement :

| Jeton | Sombre | Clair | Usage |
| --- | --- | --- | --- |
| `--edit-select` | `var(--info)` | `var(--info)` | Contour de sélection, poignées, lasso |
| `--edit-valid` | `var(--ok)` | `var(--ok)` | Trous où le composant peut se poser |
| `--edit-invalid` | `var(--error)` | `var(--error)` | Trous refusés, fantôme refusé |
| `--edit-surface` | `rgb(22 27 34 / .96)` | `rgb(255 255 255 / .96)` | Fond des éléments flottants : presque opaque, pour que le texte d’un inspecteur ne se lise pas sur les trous de la plaque |
| `--edit-shadow` | `0 8px 24px rgb(0 0 0 / .45)` | `0 8px 24px rgb(28 36 48 / .16)` | Ombre des éléments flottants |
| `--edit-radius` | `10px` | `10px` | Rayon des éléments flottants (6 px pour leurs boutons) |

- Éléments flottants : fond `--edit-surface`, `backdrop-filter: blur(12px)` (avec un fond opaque `--panel` en repli), bordure 1 px `--panel-edge`, ombre `--edit-shadow`.
- **Couleur** : l’accent (`--accent`) est réservé à l’action principale (Run, Save). Un état actif (bascule, appareil affiché, outil) prend `--info`, un onglet choisi une surface relevée (`--tab-selected`), un avertissement `--warn`.
- **Polices** : uniquement `var(--sans)` et `var(--mono)`. Aucune police nommée, aucune police web (#67 : une pile de polices coûte 0,9 s au démarrage).
- **Icônes** : SVG en ligne, 16 px, trait de 1,5 px, `currentColor`. Aucune bibliothèque d’icônes, aucune émoticône.
- **Aucune dépendance nouvelle**, aucune ressource chargée depuis le réseau : tout est embarqué par CMake.
- Cibles de pointage d’au moins 28 px à la souris et 44 px au doigt. Contraste AA dans les deux thèmes, vérifié.
- Focus : anneau de 2 px `--edit-select`, décalé de 2 px, sur tout élément atteint au clavier.

### Mouvement

| Durée | Courbe | Usage |
| --- | --- | --- |
| 90 ms | `ease-out` | Survol, changement d’outil |
| 140 ms | `cubic-bezier(.2, .8, .2, 1)` | Pose d’un composant (échelle 1,08 → 1), accrochage |
| 220 ms | `cubic-bezier(.2, .8, .2, 1)` | Apparition d’un élément flottant (opacité et 6 px de translation) |
| 260 ms | `cubic-bezier(.34, 1.56, .64, 1)` | Retour d’un composant refusé à sa place (léger dépassement) |

- Pendant un glisser, seule la propriété `transform` change, une fois par image (`requestAnimationFrame`).
- Une édition ne redessine que les composants touchés, jamais toute la plaque.
- `prefers-reduced-motion: reduce` : plus aucune translation ni mise à l’échelle, seulement des fondus de 90 ms au plus.
- Objectif : 60 images par seconde pendant un glisser sur un montage de 200 composants.

### Touches ludiques, avec retenue

- Les trous qui recevront les pattes s’illuminent sous le composant fantôme.
- Un fil se tend avec une légère courbe, comme un vrai fil de câblage, et les deux bandes de trous qu’il relie s’éclairent un instant à la pose.
- Le circuit réagit tout de suite : c’est la LED qui s’allume qui récompense le geste, pas un effet ajouté.
- Pas de son, pas de confettis, pas de mascotte.

### Clavier

Les raccourcis globaux existants restent : `Espace` (run/pause), `S` (step), `R` (reset). L’éditeur ne les reprend pas. Les raccourcis sont ignorés quand le focus est dans un champ, le terminal ou l’éditeur de sources (même garde que dans `ui/siliconforge.js`). Les raccourcis à une touche se lisent sur `event.code` quand la touche dépend de la disposition (chiffres sur un clavier AZERTY).

| Touche | Action |
| --- | --- |
| `V`, `W`, `H` | Outils Select, Wire, Hand |
| `A` ou `Ctrl+K` | Ouvrir le catalogue |
| `1` à `9` | Armer le composant de ce rang dans le dock |
| `Maj+R` | Tourner d’un quart de tour |
| `Suppr`, `Retour arrière` | Supprimer la sélection |
| `Ctrl+Z`, `Ctrl+Maj+Z` ou `Ctrl+Y` | Annuler, rétablir |
| `Ctrl+C`, `Ctrl+X`, `Ctrl+V`, `Ctrl+D` | Copier, couper, coller, dupliquer |
| `Ctrl+A` | Tout sélectionner |
| Flèches | Déplacer la sélection d’un trou (`Maj` : 5 trous) |
| `Tab`, `Maj+Tab` | Sélectionner le composant suivant, précédent |
| `F` | Ajuster la vue au montage |
| `Échap` | Annuler le geste en cours, puis désélectionner |
| `?` | Liste des raccourcis |

Sous macOS, `Cmd` remplace `Ctrl`.

### Textes

L’interface est en anglais, comme l’existant. Phrases courtes, verbe d’abord, sans point d’exclamation ni « please ». Une erreur dit ce qui bloque et quoi faire : « Hole e6 is taken by r-d13. Drop on a free hole. » Les identifiants techniques (`r-d13`, `e6`) sont en `var(--mono)`.

### Accessibilité

- Chaque composant de la plaque est atteignable au clavier, avec un nom accessible (« Resistor r-d13, 220 Ω, from h19 to h24 »).
- Une région `aria-live="polite"` annonce chaque édition (« LED led-1 placed on f24, f25 ») et chaque refus.
- L’information ne passe jamais par la couleur seule : un trou refusé porte aussi une croix, un diagnostic une icône.

### Définition de fini, commune aux stories

- Tests C++ en `webfront::bdd` (`Scenario`, `given`, `when`, `then`, `checkEqual`), sur le modèle de `tests/unit/CircuitDescriptionTests.cpp`.
- Spec d’IHM Jasmine dans `tests/ui/`, déclarée par `webfront_add_jasmine_test` dans `tests/CMakeLists.txt`, qui pilote la page par `window.siliconForge` (voir `tests/ui/README.md`). Toute fonction ajoutée à cette API y est documentée.
- `cd build && cmake .. && cmake --build . && ctest` passe, ainsi que la CI sur Linux, Windows et macOS.
- `docs/CIRCUITS.md` (ou `docs/CIRCUIT-EDITOR.md` une fois créé) décrit ce qui a été livré.
- La PR montre une capture dans chaque thème, et une capture animée pour tout geste.
- Commentaires de code et textes d’interface en anglais, documentation et PR en français.

## Architecture

Résumé de l’[ADR 0013](adr/0013-editeur-de-circuit.md), qui fait foi et donne les raisons et les alternatives
écartées.

```
 geste (page)            C++                                  page
 ───────────►  sf.circuit.edit(opération)
               circuit::apply ── valide ──► refus : pointeur JSON et règle ──► l’objet revient à sa place
                     │
                     ▼ accepté
               historique (200 états) ─► modèle électrique reconstruit à chaud ─► circuit rendu ─► redessin par différence
```

| Sujet | Décision |
| --- | --- |
| Édition | Une opération JSON (`add`, `remove`, `move`, `rotate`, `setProperty`, `rename`, `addWire`, `setChip`, `setBoard`, `batch`) appliquée par `circuit::apply`, qui rend un circuit validé ou une erreur localisée. Un `batch` est atomique et validé sur son état final |
| Rôle de la page | Elle prédit la validité pour guider le geste, envoie l’opération et redessine d’après le circuit rendu. Elle n’écrit jamais dans le circuit |
| Historique | En C++, par session : 200 descriptions validées, partagées par la personne, l’agent et tous les navigateurs. Vidé quand un circuit est chargé, créé ou choisi |
| Identifiants | `<type>-<n>` pour un composant ajouté ; un fil porte un `id` stable (`wire-<rang>` à la lecture d’un fichier qui n’en a pas, ou le premier `wire-<n>` libre si ce nom est pris) |
| Format | Version 1, par ajouts facultatifs. Un fichier existant se lit sans changement ; un fichier écrit par l’éditeur demande un binaire qui connaît les champs ajoutés |
| Édition à chaud | Toute opération reconstruit le modèle sans arrêter l’émulation et garde les réglages de l’utilisateur. Seul un changement de microcontrôleur ou de support provoque un reset |
| Supports | Une plaque d’essai facultative, et une puce enfichée (`chip.column`) ou portée par une carte (`chip.board`, décrite dans `boards/<id>/`). Un point de connexion d’une carte se note `@<nom>` (`@D13`) ; un trou garde sa notation (`e6`) |
| Modèle électrique | Enrichi par le régime transitoire (#136) et les semi-conducteurs non linéaires (#137), piloté par événements, sans coût pour un circuit qui n’emploie pas ces éléments |
| Catalogue | Construit à partir de `components/` et de `boards/` ; les vignettes sont dessinées par le `render.js` du composant |

### Modules

Les noms sont ceux que les stories emploient. `editor` désigne déjà l’éditeur de sources (`ui/editor.js`,
[EDITOR.md](EDITOR.md)) : l’éditeur de circuit ne le réutilise pas.

| Module | Rôle | Story |
| --- | --- | --- |
| `circuit::apply`, `schemas/circuit-operation.schema.json` | Opérations d’édition | #118 |
| `WebBridge` : `sf.circuit.edit`, `sf.circuit.undo`, `sf.circuit.redo` | Pont, historique, édition à chaud | #118 |
| `ui/breadboard.js` | Dessin du support et des composants, conversion écran ↔ point de connexion | existant, #119, #129 |
| `ui/circuit-editor.js` | Sélection, gestes, fantôme, outils, caméra | #119, #120, #121, #127 |
| `ui/inspector.js` | Propriétés du composant sélectionné | #122 |
| `ui/catalog.js` | Dock des composants courants et palette | #124, #125 |
| `circuit::Library::catalog()`, `sf.catalog()` | Catalogue servi à la page | #123 |
| `circuit::diagnose` | Diagnostics en direct et corrections | #128 |
| `boards/`, `schemas/board.schema.json` | Cartes microcontrôleur | #129, #130 |
| `window.siliconForge.circuitEditor` | API d’automatisation des specs d’IHM | toutes |

## Opérations d’édition

Livrées par #118. Toute édition, d’où qu’elle vienne, est une opération JSON appliquée par `circuit::apply`
(`include/siliconforge/circuit/Description.hpp`) et validée d’abord par
[`schemas/circuit-operation.schema.json`](../schemas/circuit-operation.schema.json), puis par `validateCircuit` sur le
circuit qui en résulte.

| Opération | Exemple | Effet |
| --- | --- | --- |
| `add` | `{"op":"add","type":"led","at":{"anode":"f24","cathode":"f25"},"properties":{"color":"green"}}` | Ajoute un composant. `id` facultatif ; sinon `<type>-<n>` avec le plus petit `n` libre. Les propriétés absentes gardent la valeur par défaut du type |
| `remove` | `{"op":"remove","ids":["led-1","wire-3"]}` | Supprime des composants et des fils |
| `move` | `{"op":"move","id":"r-d13","holes":{"b":"h20"}}` | Déplace des bornes (`from`, `to` pour un fil) ; les autres restent |
| `rotate` | `{"op":"rotate","ids":["pot-a0"],"quarterTurns":1}` | Quarts de tour dans le sens horaire : une pièce seule autour de sa première borne, un groupe autour de son centre arrondi au trou. Un dipôle `span` ne tourne que par demi-tours ; une empreinte `fixed` gagne `rotation` (0, 90, 180, 270), sauf si son type dit `footprint.rotatable: false` (#120) |
| `setProperty` | `{"op":"setProperty","id":"r-d13","name":"resistance","value":4700}` | Règle une propriété déclarée par le type ; `color` pour un fil |
| `setView` | `{"op":"setView","id":"tft","view":{"offset":[0,120]}}` | Règle des indications de dessin (`view`) d’un composant ou d’un fil ; `null` en retire une (#119) |
| `rename` | `{"op":"rename","id":"led-1","to":"status-led"}` | Change l’identifiant d’un composant ou d’un fil. Refusé sur `/to` si un autre composant ou fil le porte (« The id r-d13 is taken »), ou s’il ne suit pas le motif `^[a-z][a-zA-Z0-9-]*$`. Rien d’autre dans le fichier ne désigne un identifiant (les bornes désignent des trous) : rien d’autre ne change. Les scénarios de banc et l’agent, qui désignent les composants par leur identifiant, doivent employer le nouveau (#122) |
| `addWire` | `{"op":"addWire","from":"a13","to":"B-13","color":"black"}` | Ajoute un fil ; sans `id`, il reçoit le plus petit `wire-<n>` libre |
| `setChip` | `{"op":"setChip","column":8}` | Fait glisser la puce ; les composants ne suivent pas. Refusé si une patte tombe dans un trou occupé ou hors de la plaque, sur `/chip/column` (#119) |
| `setBoard` | `{"op":"setBoard","board":{"columns":17,"layout":"mini"}}` | Change le format (`full`, `half`, `mini`, `rails`, `railSplit`) ou la longueur de la plaque. Refusé, sur `/board`, avec **tous** les composants et fils dont un point n'existe plus (#129). `setChip` accepte aussi `"board":"breakout-soic14"` (ou `null`) |
| `setName` | `{"op":"setName","name":"Night light"}` | Change le nom du circuit, celui que montre la barre du haut (#126) |
| `batch` | `{"op":"batch","operations":[…]}` | Applique plusieurs opérations, tout ou rien, validées sur l’état final seulement |

`apply` rend le circuit validé et les identifiants créés, dans l’ordre (`Edited::created`), ou une `EditError` :
`UnknownComponent`, `UnknownType`, `UnknownOperation` ou `Invalid`, avec un pointeur JSON et la règle enfreinte. Une
règle du circuit (trou occupé, valeur hors bornes) est signalée **dans le circuit résultant** (`/components/3/at/b`),
comme `validateCircuit` ; une opération mal formée, un identifiant ou un type inconnu, **dans l’opération**
(`/operations/2/id`). `apply` ne lève jamais d’exception pour une opération mal formée. Une opération nouvelle s’ajoute par une entrée de la table `operations()` de
`src/circuit/Description.cpp` et une définition du schéma.

### Pont, historique et automatisation

| Fonction | Rend |
| --- | --- |
| `sf.circuit.edit(opération)` | `{"revision": n, "created": ["led-1"]}` |
| `sf.circuit.amend(opération, révision)` | Comme `sf.circuit.edit`, mais l’édition rejoint dans l’historique celle qui a rendu `révision`, tant que le circuit en est toujours là : une seule annulation les reprend toutes. Sinon (une annulation, une autre page ou l’agent est passé entre les deux), c’est une édition à part (#122) |
| `sf.circuit.undo()`, `sf.circuit.redo()` | `{"revision": n}` ; sans effet et sans erreur quand la pile est vide |

- `WebBridge::editCircuit` applique l’opération et rebranche la puce **sans arrêter l’émulation** : les états réglés
  à la main (bouton tenu, potentiomètre, générateur) et les sondes posées sur une broche restée sur la plaque survivent.
  Un refus laisse le circuit tel quel.
- L’historique garde les **200** dernières descriptions. Il est partagé par la page, l’agent et tous les navigateurs
  d’une session, et vidé quand un circuit est chargé ou choisi, ou que le microcontrôleur change. Une édition après
  une annulation vide la pile de rétablissement. Il n’est pas enregistré avec la session ; le circuit, si.
- L’état poussé à la page porte `canUndo` et `canRedo`, à côté de `circuitRevision`, et `circuitEpoch`, qui ne change
  qu’au chargement ou au choix d’un circuit : la page garde ses sondes à travers une édition, comme le C++.
- Codes d’erreur : `siliconforge.unknownComponent` pour un identifiant inconnu, `siliconforge.invalidEdit`
  (« `<pointeur JSON>: <règle>` ») pour tout autre refus. `sf.component.move` passe par la même édition (il s’annule
  donc comme le reste) et garde ses codes : `siliconforge.invalidPlacement` pour un placement refusé.
- Une opération est limitée en taille comme une description de circuit (`jsonLimit`, mode SaaS).
- Une pièce renommée garde ce que l’utilisateur y a réglé (bouton tenu, potentiomètre, générateur), sous son nouvel
  identifiant, comme à l’annulation et au rétablissement du renommage. `apply` rend les renommages
  (`Edited::renamed`, de l’identifiant d’avant à celui d’après, composés dans un `batch` ; une pièce que le même
  `batch` ajoute ou retire n’en a pas), et chaque entrée de l’historique garde ceux qui la ramènent. Ce qui était
  réglé sur une pièce retirée ne passe pas à celle qui reprend son identifiant.
- Côté page : `window.siliconForge.circuitEditor` (`edit`, `amend`, `undo`, `redo`, `canUndo`, `canRedo`), décrit dans
  [`tests/ui/README.md`](../tests/ui/README.md).

## Sélectionner, déplacer, supprimer

Livré par #119. L’édition vit dans `ui/circuit-editor.js` ; `ui/breadboard.js` ne fait plus que dessiner et lui expose
la géométrie de la plaque (trous, empreintes, trous occupés, conversion écran ↔ trou).

- **Redessin par différence.** Après une édition, la vue compare la « signature » de chaque pièce (sa description, et
  ce que ses voisins lui donnent : la broche et la couleur de fil de chacun de ses trous) et ne redessine que les
  pièces ajoutées, retirées ou changées. Les autres gardent leurs nœuds SVG. Un changement de plaque ou de puce
  (`setChip`) reconstruit la vue ; la sélection survit tant que ses pièces existent.
- **Sélection** : un clic sur une pièce, un fil ou la puce ; `Échap` ou un clic dans le vide désélectionne ; `Tab` et
  `Maj+Tab` parcourent les pièces de gauche à droite puis de haut en bas, et sortent de la plaque après la dernière (un
  seul arrêt de tabulation pour la plaque : la pièce sélectionnée). La puce s’appelle `":chip"` dans une sélection,
  ce qu’aucun identifiant ne peut être. Contour de 1,5 px `--edit-select` à 3 px de
  la silhouette (filtre SVG `ce-outline`), à 40 % au survol. La pastille au-dessus de la sélection donne les limites
  du type (« Resistor · 7 holes (2–12) »), l’identifiant, **Duplicate** (désactivé, #120) et **Delete**.
- **Déplacement** : toute pièce se glisse, accrochée à la position valide la plus proche à moins de deux trous ; les
  trous d’arrivée s’éclairent en `--edit-valid`, ou en `--edit-invalid` avec une croix, la pièce translucide, quand il
  n’y en a pas. Une extrémité de dipôle se glisse jusqu’à la limite de l’empreinte. Un bouton poussoir ou un
  potentiomètre s’actionne d’un clic ou d’un glisser tant qu’il n’est pas sélectionné, et se déplace une fois
  sélectionné. La puce glisse horizontalement (`setChip`). Flèches : un trou, `Maj` : cinq. `Échap` annule le geste.
- **Refus** : la pièce revient à sa place (260 ms) et la raison s’affiche 4 s au point de relâchement, reformulée
  (« Hole e6 is taken by r-d13. Drop on a free hole. ») ; le bandeau d’erreur du circuit n’est plus utilisé.
- **Écrans et instruments** : la plaque flottante d’un écran garde son décalage libre dans le circuit
  (`view.offset`, opération `setView`), et non plus dans le `localStorage` du navigateur. Une position qu’y avait
  laissée une version précédente est lue une fois et versée dans le circuit.
- **Suppression** : `Suppr` ou `Retour arrière`, fondu de 140 ms, message « Deleted r-d13 · Undo » 5 s en bas au
  centre. La puce ne se supprime pas ; l’aide contextuelle le dit.
- **Annuler, rétablir** : `Ctrl+Z`, `Ctrl+Maj+Z`, `Ctrl+Y`, et deux boutons en haut à droite, désactivés selon
  `canUndo` et `canRedo`. Ce qu’une annulation change clignote une fois (400 ms).
- **Accessibilité** : chaque pièce est focalisable, avec un nom accessible (« Resistor r-d13, 220 Ω, from h15 to
  h22 ») ; une région `aria-live="polite"` annonce chaque déplacement, suppression, annulation et refus.
- `circuit.types` servi à la page porte désormais les `properties` de chaque type, pour ces noms et pour l’inspecteur.
- Automatisation : `siliconForge.circuitEditor.selection`, `select(ids)`, `remove(ids)` ; spec `UI-CircuitEditor`
  (`tests/ui/circuit-editor.spec.js`).

## Plusieurs pièces, copier-coller, tourner

Livré par #120.

- **Sélection multiple** : `Maj` + clic ajoute ou retire une pièce, `Ctrl+A` sélectionne tout sauf la puce, un glisser
  depuis le vide trace un lasso (bord `--edit-select`, fond à 10 %) qui sélectionne en direct tout ce qu’il touche
  (`Maj` : ajoute à la sélection). Chaque membre est détouré, un cadre en pointillé entoure le groupe, la pastille dit
  « 4 components ».
- **Groupe** : un glisser sur un membre déplace le groupe en bloc (un seul `batch` de `move`) ; il est refusé en entier
  si un membre ne trouve pas de place, ses trous fautifs en `--edit-invalid`. Les fils dont les deux extrémités sont
  dans des bandes de trous qu’utilisent les membres suivent. Flèches, suppression et annulation agissent sur le
  groupe en une seule action.
- **Fragments** : `Ctrl+C` / `Ctrl+X` gardent la sélection dans le presse-papiers de la page, et dans celui du système
  sous forme de JSON (`{"siliconforge":"circuit-fragment","components":[…],"wires":[…],"footprints":{…}}`, les empreintes de ses types en plus, pour un circuit qui ne les emploie pas encore). `Ctrl+V` (ou un collage
  depuis un menu) arme le fragment comme un **fantôme** à 55 % sous le pointeur, accroché à la position libre la plus
  proche à moins de deux trous ; un clic le pose (un seul `batch` d’`add` et d’`addWire`), `Échap` l’abandonne. Sans
  pointeur sur la plaque, il est posé à la première place libre. Un texte du presse-papiers qui n’est pas un fragment
  n’est pas une erreur ; après une copie faite dans la page, un message dit que rien n’est collé. Après une copie que le
  presse-papiers du système a refusée (#153), la page colle son propre fragment tant que le texte du système est celui qui
  s’y trouvait au moment du refus (même un fragment plus ancien), ou s’il n’est pas un fragment et que ce texte n’a pas pu
  être lu. Un collage demandé avant que le refus soit connu attend la réponse du presse-papiers ;
  `Échap`, une autre copie, un changement d’outil ou de circuit l’abandonnent (une simple retouche
  du circuit, non). Limite : une page ne voit
  pas les copies faites ailleurs, elle ne compare que des textes ; un texte identique à celui du refus, copié de nouveau,
  est pris pour l’ancien, et sans lecture au moment du refus tout texte qui n’est pas un fragment est remplacé par celui
  de la page. Le fantôme sert aussi au dock (#124) : `circuitEditor.arm(fragment, {sticky, footprints})`.
- **Dupliquer** : `Ctrl+D` ou le bouton de la pastille pose une copie à la première place libre vers la droite, puis
  vers le bas ; la copie devient la sélection, un message dit quand la plaque est pleine.
- **Tourner** : `Maj+R` tourne la sélection (animation de 140 ms) ou le fantôme. Le contexte de `render.js` reçoit
  `ctx.rotation` ; `ctx.at` porte déjà les trous tournés. Les afficheurs (`lcd1602`, `lcd1602-i2c`, `tft-*`,
  `seven-segment`) sont `rotatable: false` : leur connecteur reste dans une rangée.
- Automatisation : `duplicate()`, `rotate()`, `clipboard`, `arm(fragment, options)`, `disarm()`, `armed`, `settled()` ;
  spec `UI-CircuitEditorMulti` (`tests/ui/circuit-editor-multi.spec.js`).
## Câbler

Livré par #121. L’outil Wire et les nets vivent dans une section délimitée de `ui/circuit-editor.js` (« Wire tool ») ;
le calcul des nets est dans `ui/breadboard.js`.

- **Outils** : une barre en haut à gauche, **Select** (`V`, par défaut) et **Wire** (`W`), un seul actif
  (`aria-pressed`). Avec Wire, le curseur devient une croix fine et l’aide dit « Click a hole to start a wire · … ».
  `Échap` ou `V` revient à Select.
- **Tracer** : avec Wire, un clic sur un trou libre fait partir le fil, un second clic sur un trou libre le pose
  (`addWire`) ; l’outil reste armé. Avec Select, un glisser qui part d’un trou libre (hors d’une pièce) ou d’une patte de
  la puce trace aussi un fil, posé au relâchement ; un simple clic garde son effet (désélectionner, piloter la broche).
  Une patte de la puce donne le trou libre de sa bande le plus proche de la puce (`g` à `j` au-dessus, `d` à `a`
  au-dessous).
- **Pendant le tracé**, le fil suit le pointeur avec une courbe de Bézier quadratique dont la flèche vaut 12 % de sa
  longueur, vers le bas, et s’accroche au trou à moins d’un demi-pas. La bande du trou visé s’éclaire (halo
  `--edit-select` à 35 %), avec une étiquette de ce qu’elle porte : « D13 », « 5 V », « GND », ou rien. Un trou occupé
  ou trop loin porte une croix `--edit-invalid` et l’étiquette dit pourquoi (« Taken by r-d13 », « Too long: 26 of 24
  holes ») ; le clic est alors sans effet. `Échap` abandonne le fil sans rien créer ni rien laisser dans l’historique.
  À la pose, les deux bandes reliées s’éclairent 400 ms (sans animation sous `prefers-reduced-motion`).
- **Couleur proposée** : `red` si une extrémité est sur un rail `+`, `black` sur un rail `−` ; sinon la première couleur
  de la palette (red, black, yellow, green, blue, orange, white) qu’aucun fil arrivant dans la bande d’une extrémité ou
  dans une bande voisine (colonne d’à côté, même moitié) ne porte, en partant de la couleur du dernier fil tracé ou peint
  à la main (un fil d’alimentation, coloré d’office, ne compte pas).
- **Retouche** : un fil sélectionné montre dans sa pastille les sept couleurs (pastilles de 16 px dans des cibles de
  28 px, nom accessible, la couleur active cerclée) ; un clic applique `setProperty` sur `color`. Ses extrémités sont
  des poignées qui le rebranchent, avec le même éclairage de bande et la même étiquette. `Suppr` le supprime. Un
  double-clic sur un fil sélectionne tous les fils de son net. Chaque action s’annule séparément.
- **Nets** : `board.net(trou)` rend les bandes reliées au trou par les fils, leurs trous et l’étiquette du net (la
  broche de la puce, sinon le rail), calculés côté page à partir du circuit dessiné. Une bande, ce sont les trous `a` à
  `e` ou `f` à `j` d’une colonne ; un rail est relié sur toute sa longueur. Avec Select, survoler un trou, une patte ou
  une borne pendant 300 ms éclaire tout le net et affiche son étiquette. `netLabel`, que les écrans emploient, en est
  la partie « broche ».
- **Ordre de dessin** : les fils se dessinent au-dessus des composants (ils restent sous la puce, à côté de laquelle
  ils s’arrêtent, et sous les plaques d’écran), dans l’ordre de création.
- **Clavier** : avec Wire, un curseur de trou (anneau `--edit-select` de 2 px) se déplace aux flèches (`Maj` : cinq
  trous, les trous absents des rails sont sautés) ; `Entrée` pose une extrémité. Chaque trou atteint est annoncé dans la
  région `aria-live` avec ce qu’il porte (« Hole j15, D13 ») ou pourquoi il est refusé.
- Automatisation : `siliconForge.circuitEditor.tool`, `setTool(name)`, `net(hole)` ; spec `UI-CircuitEditor-Wires`
  (`tests/ui/circuit-editor-wires.spec.js`).
## Inspecteur

Livré par #122. `ui/inspector.js` montre, dans une carte flottante de 264 px à 12 px du bord droit de la plaque, les
propriétés de la sélection ; elle apparaît avec elle (220 ms, fondu seul avec `prefers-reduced-motion`) et disparaît
avec elle. Quand la sélection est sous la carte, la carte passe au bord gauche. Sous 720 px de large, c’est un tiroir
en bas. `ui/circuit-editor.js` ne lui donne que la sélection (`inspector.show({board, selection, layerOf})`, à chaque
changement de sélection et à chaque circuit redessiné), chaque image (`update(state)`) et la touche `Entrée`
(`focus()`).

- **En-tête** : une vignette du composant dessinée par son `render.js` avec ses propriétés du moment (elle suit la
  saisie : les anneaux de la résistance changent avec la valeur, la LED change de couleur), le nom du type, son
  identifiant et la description du type. L’identifiant se modifie au clic : le motif et l’unicité sont vérifiés à la
  frappe, et `Entrée` ou la perte du focus envoie `rename`. La sélection suit la pièce renommée.
- **Bornes** : le trou de chaque borne et le nom de son net, celui de la broche de la puce qu’il atteint par les
  bandes et les fils (« D13 », « GND », « VCC ») ; un rail n’a pas de nom à lui. Survoler ou atteindre au clavier une
  ligne éclaire les trous du net sur la plaque.
- **Champs**, générés depuis `circuit.types[<type>].properties`, sans aucun nom de type dans le code :

  | Propriété | Champ |
  | --- | --- |
  | `number` avec `unit` | Texte aligné à droite, unité à côté. Accepte `4700`, `4.7k`, `4k7`, `100n`, `16M`, `2,2k` (préfixes p, n, u ou µ, m, k, M, G, unité facultative). Affiche la valeur normalisée (« 4.7 k ») à la perte du focus |
  | `number` sans unité | Champ numérique, pas de 1 si la valeur par défaut et les bornes sont entières, sinon 1 % de l’étendue |
  | `enum` de 5 valeurs au plus | Boutons segmentés ; pastilles de couleur pour une propriété nommée `color` |
  | `enum` plus long | Liste déroulante |
  | `boolean` | Interrupteur |
  | `string` libre | Champ texte, envoyé à `Entrée` ou à la perte du focus |

- **Scrub** : glisser le libellé d’un champ numérique change la valeur d’un pas tous les 6 px (`Maj` : dix pas).
- **Séries** : pour Ω, F et H, les flèches passent à la valeur E12 voisine (`Maj` : E24) et trois valeurs de la série
  sont proposées sous le champ ; pour une autre unité, le pas est 1 % de l’étendue (`Maj` : 10 %).
- **Effet immédiat** : chaque valeur valide est envoyée aussitôt par `setProperty` (un `batch` pour plusieurs pièces),
  le modèle et le dessin suivent pendant la saisie. Une valeur hors bornes est signalée sous le champ (« Between 0.5 V
  and 5 V. »), en `--edit-invalid`, et n’est pas envoyée ; un refus du C++ s’affiche de même.
- **Historique** : une rafale de changements d’un même champ est une seule entrée. Le premier changement est une
  édition ; les suivants passent par `sf.circuit.amend` avec la révision rendue par le précédent, jusqu’à 500 ms sans
  changement ou la perte du focus. Pendant une rafale rapide, seule la dernière valeur en attente est envoyée.
- **Reset** : un bouton discret ramène une propriété à sa valeur par défaut ; il n’apparaît que si elle en diffère.
- **Sélection multiple** : même type, les propriétés communes, « Mixed » pour celles qui diffèrent, et un seul `batch`
  pour toutes ; types différents, le nombre de pièces par type et aucun champ. Un fil montre sa couleur et sa longueur ;
  la puce son microcontrôleur, son boîtier (`package` dans `sf.chip()`) et sa colonne, réglable (`setChip`).
- **Clavier et accessibilité** : `Entrée` sur une pièce sélectionnée place le focus dans le premier champ, `Échap` le
  rend à la pièce. La carte est un `<form>` avec un `role="group"` par section ; chaque champ a un `<label>` (le nom de
  la propriété mis en forme, `forwardVoltage` → « Forward voltage »), la `description` du schéma en infobulle et en
  `aria-describedby`, comme le message d’erreur.
- La vignette est dessinée par une aide interne de l’inspecteur, qui appelle le module de rendu du type ;
  `SiliconForge.components.preview` de #123 la remplacera quand les deux seront fusionnées.
- Automatisation : `siliconForge.circuitEditor.amend` et `siliconForge.circuitEditor.inspector`, décrits dans
  [`tests/ui/README.md`](../tests/ui/README.md) ; spec `UI-CircuitEditorInspector`
  (`tests/ui/circuit-editor-inspector.spec.js`).

## Le dock des composants courants

Livré par #124, dans `ui/catalog.js`. Une barre flottante centrée en bas du canevas, à 12 px du bord, haute de 56 px,
de rôle `toolbar`.

- **Les courants** : une tuile de 44 px par type marqué `catalog.common`, dans l’ordre de son rang (fil, résistance,
  LED, bouton poussoir, potentiomètre), avec sa vignette vivante (`SiliconForge.components.preview`, #123) et son
  chiffre de raccourci. Au survol, la tuile monte de 2 px, la vignette s’allume (`{brightness: 1}`) et une infobulle
  donne, après 400 ms, le nom, la première phrase de la description et le raccourci.
- **Les récents** : les trois derniers types posés qui ne sont pas des courants, d’où qu’ils viennent (le dock,
  `circuitEditor.edit`, l’agent par la page), gardés avec les préférences (par l’application dans sa fenêtre, par le `localStorage` dans un navigateur) ; sans stockage, rien ne casse.
- **Catalog** (`A`) : présent et désactivé jusqu’à la palette (#125).
- **Armer** : un clic sur une tuile, une touche `1` à `9` (lue sur `event.code` : un clavier AZERTY n’a pas besoin de
  `Maj`), `Entrée` sur une tuile, ou un glisser depuis la tuile. Le composant devient le **fantôme** de l’éditeur (le
  mécanisme du collage, #120), dans la forme de sa `catalog.placement`, accroché, trous d’arrivée éclairés ; la tuile
  porte un anneau `--edit-select` tant qu’il est armé. Le fil du dock arme l’outil Wire (#121).
- **Poser** : un clic sur la plaque pose (`add`, animation de pose) ; la pièce devient la sélection, l’inspecteur
  s’ouvre dessus (#122). `Maj` + clic pose et garde le composant armé. `Maj+R` le tourne, `Échap` ou un clic droit le
  désarme. Au clavier, les flèches déplacent le fantôme de trou en trou depuis le centre de la plaque et `Entrée` le
  pose. Presser sur la plaque puis glisser pose un dipôle en deux temps : la première borne reste au trou pressé, la
  seconde suit le pointeur dans les limites de l’empreinte.
- **Variantes** : un clic droit ou un appui long (350 ms) ouvre les `catalog.presets` de la tuile ; la variante choisie
  est armée, et devient celle de la tuile pour cette personne.
- Le dock s’efface (opacité 0, 220 ms) quand le pointeur passe dessous pendant un glisser.
- **Plaque nue** : le premier composant posé crée le circuit. Le pont part de `circuit::empty(mcu, colonnes)` (une
  description valide, la puce centrée sur une plaque de `max(30, broches / 2 + 10)` colonnes, celle que la page
  dessine) ; son annulation rend la plaque nue.
- Automatisation : `siliconForge.circuitEditor.dock` (`tiles`, `recents`, `armed`, `arm(type, properties)`,
  `element`, `ready`), `circuitEditor.dragging` ; specs `UI-CircuitEditorDock` et `UI-CircuitEditorDockBare`.

## Partir de zéro, enregistrer, ne rien perdre

Livré par #126, dans `ui/circuit-files.js` (la page) et `WebBridge` (le C++, qui fait le travail).

- **Nouveau circuit** : le bouton **New** de la barre du haut, ou « New circuit… » en tête de la liste **Circuit**,
  ouvre une carte ancrée au bouton (pas une fenêtre modale : `Échap` ou un clic ailleurs la ferme) : le nom (« Untitled
  circuit »), le microcontrôleur (le courant présélectionné) et la longueur de la plaque (30, 60 ou une valeur de 10 à
  512 colonnes). **Create** appelle `sf.circuit.create({mcu, columns, name})`, qui charge `circuit::empty` et vide
  l'historique ; le microcontrôleur repart d'un reset et garde son firmware s'il reste le même (un autre
  microcontrôleur n'a pas de firmware chargé). Une plaque trop courte pour le boîtier est refusée dans la carte, avec
  la règle du C++.
- **L'état vide** : tant que le circuit n'a ni composant ni fil (ou sur une plaque nue), des cartes de départ et la ligne
  « or press A to browse the catalog, 1–5 for common parts » s'affichent au-dessus de la plaque, dans le flux de la
  vue : elles la décalent sans la recouvrir, et disparaissent à la première pose. Chaque carte montre les vignettes de
  ses composants (`SiliconForge.components.preview`, LED allumée). Un clic appelle `sf.circuit.start(id)` : un seul
  `batch` (une seule annulation), le firmware de l'exemple (`example`) quand ce microcontrôleur est celui de l'exemple,
  puis l'émulation est lancée. La page montre ensuite les composants puis les fils un à un, 120 ms d'écart (fondu de
  90 ms sous `prefers-reduced-motion`) : l'animation est purement visuelle.
- **Cartes de départ** : `circuits/starters/<id>.json`, embarquées (`circuit::builtinStarters`) : `title`,
  `description`, `rank` (l'ordre), `example` (un identifiant de `sf.examples()`), et des `components` et `wires` dont
  les trous s'écrivent `"<broche>:<rangée>:<décalage>"` (`"D13:h:7"`) : `décalage` colonnes à droite de la patte de la
  broche nommée (un port `PB5` ou une étiquette `D13`, `A0`), dans une rangée vue d'une patte au-dessus de la rainure
  (`f` à `j`, rails `T+` et `T-`) ; pour une patte au-dessous, les rangées se reflètent (`e` à `a`, `B+` et `B-`). Un
  trou de rail qui tombe dans une coupure du rail (toutes les six colonnes, comme la plaque est dessinée) recule d'une
  colonne. `circuit::placeStarter` rend le `batch` validé sur le circuit vide, ou une erreur localisée : une carte dont
  une broche manque à la puce (l'ATtiny424 et l'ATmega2560 n'ont ni `D13`, ni `D2`, ni `A0`), ou que la plaque ne
  contient pas, n'est pas proposée (`sf.circuit.starters()`). Les rails sont des sources idéales (ADR 0005) : une
  carte n'a pas à relier les pattes `GND` et `VCC`.
- **Nom et modifications** : le nom du circuit est dans la barre du haut ; un clic le rend éditable (`Entrée` envoie
  `setName`, `Échap` annule). Une puce `●` devant le nom, de nom accessible « Unsaved changes », signale que le circuit
  diffère de ce qui a été lu ou enregistré (une annulation qui y revient l'efface). L'état poussé porte `circuitOrigin`
  (`builtin`, `file`, `loaded`, `new`, `draft`), `circuitFile`, `circuitVersion`, `circuitModified` et `draft`.
- **Enregistrer (poste local)** : `Ctrl+S` (ou **Save**) écrit `circuits/<nom-en-minuscules-avec-tirets>.json` du projet
  par `sf.circuit.save(chemin, version)`, qui passe par le service de fichiers de l'éditeur des sources
  (`project::Project`) : `circuit::format`, puis `write` (refusé si le fichier n'est plus la version lue) ou, pour un
  premier enregistrement, `create`, qui pose le fichier par un lien physique et ne remplace jamais un fichier présent.
  La première fois, une carte demande de confirmer le nom du fichier ; **Save as…** (`Ctrl+Maj+S`) en propose un autre.
  Si le fichier a changé sur le disque (l'agent l'a modifié) ou existe déjà, une carte propose **Keep mine** (écrit
  par-dessus la version qui vient d'être lue) ou **Use disk** (ouvre la version du disque ; le circuit en cours devient
  un brouillon, qu'un message propose de restaurer).
- **Mode SaaS** : le circuit est enregistré avec la session (ADR 0012) ; l'indicateur affiche « Saved », `Ctrl+S`
  télécharge le fichier, et `sf.circuit.save` et `sf.circuit.open` ne sont pas enregistrés : aucun accès au disque.
  **Export** télécharge le JSON (`sf.circuit.text()`) dans les deux modes.
- **Circuits embarqués** : leur première édition en fait une copie « `<nom>` (edited) », dans la même entrée de
  l'historique (l'annuler rend le circuit embarqué) ; elle n'a pas de fichier, et son premier enregistrement demande un
  nom (`arduino-demo-edited` par défaut) : le fichier d'origine n'est jamais écrit.
- **Brouillons** : changer de circuit, en créer ou en charger un autre avec des modifications non enregistrées ne pose
  pas de question : le circuit en cours est gardé comme brouillon, dans `.siliconforge/drafts/` du projet, ou dans
  `.session/drafts/` du répertoire de la session en mode SaaS (que l'éditeur de la session ne voit pas), dix au plus.
  Un message « Restore “<nom>” » reste 8 s ; les brouillons figurent dans la liste **Circuit** sous « Drafts », avec leur
  date (`sf.circuit.restore(id)` le remet en usage, avec son fichier, et le supprime). Fermer la fenêtre du poste local
  garde le brouillon de la même façon ; il est annoncé une fois à la réouverture.
- **Liste des circuits** : `sf.circuit.list()` rend les circuits embarqués, ceux du projet (`circuits/*.json`, sous
  « Project ») et les brouillons ; la page la relit quand on ouvre la liste, après un enregistrement et à chaque
  brouillon : un circuit enregistré, ou écrit par l'agent, y apparaît sans redémarrage. Un scénario de banc le désigne
  par son chemin (`"circuit": "../circuits/night-light.json"`), et `siliconforge --circuit circuits/night-light.json`
  le relit (`tests/data/saved-blink.json`, lu par `McuCommandLine`).
- Automatisation : `siliconForge.circuitEditor.files`, décrit dans [`tests/ui/README.md`](../tests/ui/README.md) ; spec
  `UI-CircuitEditorFiles` (`tests/ui/circuit-editor-files.spec.js`), dans un projet refait avant chaque exécution
  (`tests/CircuitFilesProject.cmake`), et un cas de `UI-Saas`.

## Naviguer dans le montage

Zoomer sur une patte pour brancher un fil, reculer pour voir tout le montage (#127). Le code est `ui/camera.js`.

- **La caméra** est un état unique `{x, y, scale}`, appliqué par `transform` au groupe racine du SVG (`board.world`), jamais au `viewBox` : le zoom est une transformation que le navigateur compose, aucun composant n’est redessiné. Toutes les conversions écran ↔ plaque passent par `world.getScreenCTM()` (`board.pointIn`). Échelle de 25 % à 800 % ; au-delà, un geste continu résiste puis revient (160 ms) ; la vue garde au moins 20 % de la plaque en vue.
- **Gestes** : `Ctrl` + molette ou pincement du pavé tactile : zoom centré sur le pointeur (le point sous le pointeur ne bouge pas). Molette : déplacement vertical, `Maj` + molette : horizontal ; quand la vue tient entière dans le canevas, la molette défile la page comme avant. Au-dessus d’un panneau qui défile (catalogue, inspecteur, liste des problèmes), elle fait défiler ce panneau et la vue ne bouge pas. Outil **Main** (`H`, `Échap` pour en sortir) ou bouton du milieu : glisser la vue, avec une inertie de 200 ms au plus. Glisser une pièce ou un fil à moins de 32 px d’un bord fait défiler la vue, d’autant plus vite que le pointeur est près du bord. Un doigt dans le vide déplace la vue, deux doigts zooment et déplacent ; un doigt sur une pièce la sélectionne et la déplace.
- **Clavier** : `+` et `-` (pavé numérique compris) ou `Ctrl` + `=` zooment par pas de 25 points, centrés sur la sélection sinon sur le centre ; `F` ajuste au montage entier (marge de 24 px) ; `Maj+F` à la sélection ; un double clic dans le vide ajuste au montage. Les transitions du clavier et des boutons durent 220 ms (instantanées sous `prefers-reduced-motion`) ; celles d’un geste continu ne sont pas animées.
- **Commandes** : en bas à droite du canevas, `−`, le pourcentage (un clic revient à 100 %), `+` et **Fit**, chacun avec son raccourci en infobulle.
- **Lisibilité** : au-delà de 300 %, la classe `bb-zoom-near` affiche le nom de chaque trou (« e6 », `var(--mono)`) et écrit sur la puce toutes les fonctions de chacune de ses pattes ; en dessous de 60 %, `bb-zoom-far` efface les étiquettes secondaires. Les poignées de sélection mesurent 8 pixels à l’écran, quels que soient le zoom et la taille de la fenêtre (contre-échelle CSS) avec une zone sensible de 44 unités ; les rayons du filtre de contour suivent l’échelle.
- **Coût d’une image** : un changement de caméra ne redessine aucune pièce et ne restyle pas la plaque (la contre-échelle des poignées n’est posée que sur la couche qui les porte ; le texte du SVG est en `text-rendering: geometricPrecision`, sans quoi WebKit le recompose à chaque échelle). Les specs mesurent 60 images où la vue bouge. Partout, CI comprise, le travail d’une image (caméra, styles, mise en page) doit tenir en 16 ms pour 9 images sur 10. La cadence, peinture comprise (médiane des intervalles d’au plus 17 ms, un écran à 60 Hz), n’est exigée que sur une machine avec GPU : après la construction, depuis la session graphique, `tests/ui/measure-frame-period.sh [répertoire de build]` ouvre les deux specs dans des fenêtres, qui doivent rester visibles, et sort en erreur si l’une échoue (Linux). Sans GPU elle n’est pas tenue : sur le runner Linux de la CI, une image toutes les 71 à 72 ms avec 200 composants et toutes les 62 à 68 ms avec la carte Mega. Mesures sur une session Wayland (Radeon AI PRO R9700, Ryzen 9 3900X) : avec 200 composants, tenue dans 6 passages sur 6 ; avec la carte Mega, tenue dans 6 passages sur 10 avant la correction ci-dessous (médiane de 17 à 19 ms, travail de 6 à 7 ms), puis dans 10 passages sur 10 (médiane de 17,0 ms, travail de 2 ms). La cause : une fois la vue passée au-delà de 300 %, les 400 noms de trous restaient dans le dessin, cachés par une feuille de style ; ils coûtaient 5 ms par image au mouvement de la caméra. `ui/camera.js` les retire du dessin quand la vue s’éloigne, et n’écrit plus les classes de zoom que lorsqu’elles changent. Sur la même session, le glisser de 20 composants de `circuit-editor-load` n’est pas tenu : une image toutes les 26 à 31 ms (10 passages sur 10), pour 10 à 11 ms de travail. Le coût est celui de la peinture d’un SVG de 9 000 nœuds (#221) : en masquant tour à tour chaque couche, les 4 000 trous (un `<rect>` chacun) pesaient 14 ms par image, les pièces immobiles 7 ms, les fils et le filtre de contour de la sélection presque rien. `ui/breadboard.js` dessine désormais **un tracé par rangée de trous** (`holeRow`) : le glisser de 20 résistances passe de 35 à 17-19 ms (médiane) sur la même session. WebKitGTK reste à la limite des 60 Hz avec GPU ; sa limite est acceptée à 20 ms (50 images par seconde) : la spec l’exige sous Linux, et garde 17 ms ailleurs.
- **Mémoire** : la vue est gardée par circuit et par personne (`localStorage`, repli silencieux). Un circuit jamais vu s’ouvre ajusté à son montage ; comme la plaque tient déjà dans le canevas, cet ajustement est l’identité.
- **Automatisation** : `circuitEditor.camera` : `state` (`{x, y, scale}`), `percent`, `set(state, {animate})`, `zoomAtScreen(clientX, clientY, factor)`, `stepIn()`, `stepOut()`, `fit()`, `fitSelection()`, `reset()`, `panBy(dx, dy)`.

Choix que la story ne tranchait pas : le pas du clavier est additif (25 points d’échelle, soit 100 → 125 %), les pattes de la puce n’affichent pas leur fonction complète (leur titre la porte déjà), et le défilement au bord redistribue un `pointermove` synthétique pour que la pièce suive la vue.

## La palette du catalogue

Trouver n’importe quel composant en trois frappes, ou flâner dans un catalogue rangé (#125). Le code est `ui/palette.js` (le dialogue) et `ui/palette-search.js` (la recherche, une fonction pure exportée, sans DOM ni bibliothèque).

- **Ouverture** : `A`, `Ctrl+K` ou le bouton **Catalog** du dock. Un `role="dialog"` modal de 720 × 480 px au plus, centré, à 12 % du haut du canevas, sur un voile de 30 %, apparaissant en 220 ms. `Échap` vide la recherche puis ferme ; un clic sur le voile ferme ; le focus est piégé dans le dialogue et revient à l’élément d’origine.
- **Trois colonnes** : les catégories (160 px, avec leur effectif exact, estompées si elles n’ont aucun résultat pendant une recherche), la liste (lignes de 44 px, vignette, nom avec les lettres trouvées en `<mark>`, description ; groupée par catégorie avec des intertitres collants, « Common » en tête, quand il n’y a ni recherche ni catégorie), l’aperçu (240 px : grande vignette vivante qui parcourt les états du composant en boucle de 2 s, immobile sous `prefers-reduced-motion`, description, brochage, propriétés avec leur unité, variantes en pastilles, « Used in » : les circuits fournis qui l’emploient, cliquables). Sous 720 px de large, l’aperçu passe sous la liste et les catégories deviennent une rangée de pastilles. Chaque colonne défile à la molette, avec un ascenseur toujours dessiné quand elle déborde (macOS cache le sien ; le style vaut pour toute la fenêtre).
- **Recherche** : insensible à la casse et aux accents ; chaque terme doit correspondre à un début de mot (nom, mot-clé, catégorie, variante, description) ou à une sous-suite de lettres du nom (« ptm » trouve « Potentiometer »). Classement : nom, mot-clé exact, mot-clé, variante, catégorie, lettres du nom, description ; à égalité les courants (`catalog.common`), les récents, l’ordre alphabétique. Les valeurs se cherchent : « 220 », « 4k7 », « 10k » proposent en tête « Resistor · 4.7 kΩ » avec `resistance` renseigné, sauf si un autre type porte ce mot (« 1602 ») ; un terme qui correspond à une variante (`presets`) ou à une valeur d’`enum` préremplit la propriété (« red led » donne la LED rouge). Sans résultat : le message, les trois types les plus proches (distance d’édition) et le lien vers la section « Ajouter un type de composant » de `docs/CIRCUITS.md`, dans le dépôt en ligne (l’application ne sert pas la documentation).
- **Clavier** : `↑` `↓` parcourent la liste (`role="listbox"` reliée au champ par `aria-activedescendant`, le nombre de résultats est annoncé dans une région `aria-live`), `Tab` et `Maj+Tab` passent d’une catégorie à l’autre (la colonne défile pour montrer la catégorie courante), `→` (curseur en fin de recherche) va aux variantes, aux circuits de « Used in » ou aux suggestions et `←` en revient, `Entrée` arme le composant et ferme, `Maj+Entrée` l’arme pour plusieurs poses (le fantôme reste armé : Maj+clic le pose sans le lâcher, comme avec le dock). Choisie par un clic ou `Entrée`, la pièce se pose une fois.
- **Après le choix** : le composant est armé sous le pointeur comme depuis le dock, et entre dans ses récents. Glisser une ligne ferme la palette dès que le glisser commence et le fantôme prend le relais. Une carte (catégorie **Boards**) se glisse aussi : sa vignette suit le pointeur et, lâchée sur la vue de la plaque, elle devient le support à cet endroit (carte autonome : centrée sur le pointeur ; adaptateur : à la colonne visée) ; lâchée ailleurs ou après `Échap`, rien ne change. Glisser la carte déjà en place la déplace.
- **Données** : `sf.catalog` rend aussi, pour chaque type, son `state` (le schéma de ses états, qui sert à animer l’aperçu) et `usedIn` (les circuits fournis qui l’emploient).
- **Automatisation** : `siliconForge.circuitEditor.palette` : `open()`, `close()`, `search(text)` (les résultats), `choose(type, properties)`, `isOpen`, `rows`, `active`.

Au-delà de 200 résultats, la liste est construite à mesure qu’on la regarde : les 16 premières lignes à la frappe, les suivantes quand on la fait défiler ou que le clavier y va (les lignes hors de vue ne sont pas non plus peintes, `content-visibility: auto`). L’aperçu suit à l’image d’après, et la recherche normalise le catalogue une fois, juste après l’ouverture. Les budgets à 500 types, mise en page comprise, sont 100 ms à l’ouverture et 16 ms à la frappe (`UI-CircuitEditorPalette`). Les vignettes sont créées à la demande (`IntersectionObserver`) et gardées en cache. L’animation de l’aperçu est faite de seize images par cycle, d’après les états du type : les luminosités à tour de rôle (LED RGB, afficheur 7 segments), les leviers et les touches un par un, les pixels d’un ruban, l’angle d’un servo, le collage d’un relais, sinon `brightness`, `pressed`, `position`, `lit`, `level`, `light`, `temperature`, `voltage` ou `current`.

### Les commandes

Une recherche qui commence par `>` liste les commandes des menus (File, View, Simulation, Help) sous leur chemin,
« View › Pinout » par exemple, à la place des composants : `Entrée` ou un clic fait ce que fait l’entrée du menu.
`Ctrl+Maj+P` ouvre la palette directement sur les commandes. La page montrée dans un navigateur, qui n’a pas de barre
de menus, y trouve ainsi les mêmes commandes. Sans le signe, la palette reste celle du catalogue.

## La carte du microcontrôleur à côté de la plaque (#130)

*Nouveau circuit* sur l'ATmega2560 propose la **carte Mega 2560** (présélectionnée) et pose une demi-plaque à sa droite :
la carte est dessinée au pas de la plaque, avec ses connecteurs noirs, sa sérigraphie (les noms sont masqués de loin,
les dizaines restent), sa prise USB, son quartz (décrit parmi les composants soudés de `board.json`, sur les nœuds internes `XTAL1` et `XTAL2`), la LED **L**, la LED d'alimentation et un bouton **RESET** qui
redémarre le microcontrôleur.

- **Câbler** : l'outil Fil part d'un connecteur (le halo le montre) comme d'un trou ; un fil de carte est femelle et
  se tire vers la plaque. Un second fil sur le même connecteur est refusé avec un message. Les connecteurs s'allument
  avec l'état de leur broche, comme les pattes de la puce ; **5V**, **GND** et les autres potentiels ne se pilotent pas.
- **Déplacer la carte** : la faire glisser (tenue au pas des trous). Elle garde ses fils ; elle ne peut pas se poser sur
  la plaque (message dans une bulle, la carte revient).
- **Carte seule** : sans plaque (`"breadboard": false`), le circuit se dessine, s'enregistre et se rouvre ; les gabarits
  de départ ont besoin d'une plaque et se désactivent.
- **Inspecteur** : la puce affiche la carte et sa place, et le champ **Support** change de support (vers une plaque, un
  adaptateur ou une autre carte). Les fils qui vont aux points d’une carte autonome sont listés avant d’être retirés, en une
  seule édition.
- **Choix du support** : la carte *New circuit* propose une tuile dessinée par support (`ui/supports.js`), et la palette
  du catalogue liste les cartes du microcontrôleur courant dans la catégorie *Boards*.
- Limites : `VIN` n’est pas alimenté.

## Les diagnostics en direct

Le montage dit lui-même ce qui cloche, à l’endroit du problème, et propose de le corriger d’un clic (#128).

- **Le moteur est en C++** (`include/siliconforge/circuit/Diagnostics.hpp`, `src/circuit/Diagnostics.cpp`). `Circuit::facts()` relève ce que lisent les règles (pièces, nets, broches, courants, courts-circuits) ; `Circuit::diagnose()` applique les règles dessus. Chaque règle est une fonction isolée, testée seule (`tests/unit/CircuitDiagnosticsTests.cpp`), et les seuils sont des constantes nommées (`diagnostics::ledOvercurrentFactor`, `pinWarningAmps`, `pinErrorAmps`, `seriesOhms`, `pullDownOhms`, `holdSeconds`).
- **Les règles** : `short-circuit` (error : les deux rails reliés nomme les fils en cause ; une sortie contre un rail ou une source garde le texte du modèle et désigne les fils de son net ; `overheating` (warning) : une résistance au-delà de 0,25 W, une diode ou un transistor au-delà de 0,5 W), `led-without-resistor` (warning : courant au-delà du double de `nominalCurrent`, ou LED entre une sortie et un rail sans résistance en série ; correction : une résistance de 220 Ω insérée en série), `led-reversed` (info : anode côté masse, cathode côté source, à travers les résistances ; correction : retourner la LED), `pin-overcurrent` (warning au-delà de 20 mA, error au-delà de 40 mA ; le plus grand du courant calculé de la broche et de la somme des courants des LED câblées à la broche ; error aussi quand une sortie d’un 74HC595 dépasse 35 mA, ou l’ensemble 70 mA), `floating-input` (info : une entrée sans pull-up que le firmware lit, sur un net où quelque chose arrive mais qu’aucune source n’atteint ; correction : une résistance de 10 kΩ vers la masse), `unconnected-terminal` (info), `both-ends-same-net` (info), `not-converged` (warning : le solveur non linéaire n'a pas réglé la solution autour de composants nommés ; la dernière est affichée).
- **Une correction est une opération ordinaire** de `circuit::apply`, calculée par le C++ (la page n’en fabrique aucune) : elle est essayée sur le circuit avant d’être proposée, et absente quand aucune place libre ne la permet.
- **Un diagnostic doit tenir 150 ms de temps simulé** (`diagnostics::Monitor`) pour être émis : une sortie en PWM ne fait pas clignoter un avertissement. Quand l’émulation est en pause, le temps ne passe pas et la liste est émise aussitôt. Les diagnostics sont recalculés à chaque trame (une puissance varie avec le seul temps), puis poussés avec l’état (`diagnostics`, `diagnosticsRevision`). Leur coût, mesuré (`docs/benchmarks/circuit-diagnostics.json`, cible `siliconforge_circuit_bench`) : de 0,02 à 0,1 % du temps sur les circuits des benchmarks et 0,54 % sur un circuit à diagnostics avec corrections, pour une cible de moins de 2 %.
- **Dans la page** (`ui/diagnostics.js`) : une pastille de 14 px au coin de la pièce (croix dans un cercle, triangle, point d’information : jamais la couleur seule), un halo de la même couleur sur la pièce et les trous en cause ; au survol ou au focus, une bulle avec le message et la correction en bouton, dont le survol la montre en fantôme sur la plaque et dont le clic l’applique en une seule entrée d’historique ; **Ignore** note la règle dans `view.ignored` du composant (partagé et annulable). Un compteur « N issues » dans la barre du canevas (absent quand il n’y en a pas) ouvre la liste ; choisir une ligne cadre la vue sur le composant et ouvre sa bulle ; `F8` et `Maj+F8` passent au diagnostic suivant et précédent. Pendant un glisser les pastilles sont masquées, et reviennent 300 ms après le relâchement. Le bandeau `#shorts` (`role="alert"`) est alimenté par les diagnostics `short-circuit`.
- **Limites** : `pin-overcurrent` retient le plus grand du courant calculé de la broche (sortie, ou entrée écrêtée par ses diodes de protection, #137) et de la somme des courants des LED câblées à la broche ; `led-reversed` juge l’orientation, pas l’historique de la broche ; `floating-input` tient une broche pour lue dès qu’elle l’a été depuis le reset : par `PINx` (`SBIS` et `SBIC` ne lisent que leur bit ; `IN`, `LDS` ou `LD` lisent les huit broches du port, même si le firmware n’en garde qu’une, comme `digitalRead`), par l’ADC sur sa voie, par le SPI (MISO, et SS en entrée quand il est maître) ou le TWI (SDA) ; les interruptions externes et les captures d’entrée ne sont pas émulées. Sans firmware chargé, toute entrée compte comme lue ; `overheating` juge la puissance de l’instant, avec des puissances admissibles fixes par type, et ignore les quartz.
- **Automatisation** : `circuitEditor.diagnostics` : `diagnostics`, `badges`, `bubble`, `counter`, `open(i)`, `next()`.

## Guide d’utilisation

On construit le montage sur la vue **Breadboard**, à la souris ou au clavier, pendant que le firmware tourne. L’interface
est en anglais : les noms de boutons sont repris tels quels. Sous macOS, `Cmd` remplace `Ctrl`.

![Depuis une plaque nue : la palette trouve une LED, la résistance est posée, deux fils sont tirés, la LED clignote](images/circuit-editor.gif)

### Commencer

**New** ouvre une carte : le nom du circuit, le microcontrôleur, le support et la longueur de la plaque. Sur une plaque
vide, des cartes de départ proposent un montage complet : un clic sur **Blink** pose la LED, sa résistance, ses deux
fils et le firmware d’exemple, puis lance l’exécution. Un seul `Ctrl+Z` reprend le tout.

![Un circuit neuf : les cartes de départ au-dessus de la plaque nue, le dock en bas](images/editor-new.png)

### Poser

- **Le dock**, en bas, garde les composants courants et les trois derniers posés : clic sur une tuile, touche `1` à `9`,
  ou glisser depuis la tuile.
- **La palette** (`A`, `Ctrl+K` ou **Catalog**) cherche dans tout le catalogue : taper « led », `Entrée`.
- Le composant suit le pointeur et les trous qu’il prendra s’éclairent ; un clic le pose, `Maj` + clic en pose plusieurs,
  `Échap` abandonne. Un dipôle se pose aussi en pressant sur sa première borne et en relâchant sur la seconde.
- Au clavier, les flèches déplacent le composant armé (`Maj` : cinq trous) et `Entrée` le pose.
- Une pièce posée se glisse, se tourne (`Maj+R`, quand son empreinte le permet), se duplique (`Ctrl+D`), se copie et se
  supprime (`Suppr`). Un lasso ou `Maj` + clic en sélectionne plusieurs.

![La palette du catalogue : recherche, catégories, aperçu du composant](images/editor-place.png)

### Câbler

`W` choisit l’outil fil : un clic sur le premier trou, un clic sur le second. Avec l’outil de sélection, un glisser
depuis un trou libre tire aussi un fil. Les bandes reliées s’éclairent et le nom du signal (« D13 », « GND ») suit le
pointeur. Les rails sont des sources idéales : relier une cathode au rail `−` suffit pour la masse. Au clavier, les
flèches déplacent le curseur de trou et `Entrée` pose chaque extrémité. `V` revient à la sélection.

![Deux fils tirés, de D13 à la résistance et de la LED au rail de masse](images/editor-wiring.png)

### Régler

L’inspecteur s’ouvre sur la sélection (`Entrée` y place le focus) : valeur de la résistance (`470`, `4k7`, `4.7k`),
couleur de la LED, identifiant, trous et signal de chaque borne. La valeur agit pendant la saisie ; `Échap` rend le
focus à la pièce.

![L’inspecteur d’une résistance : sa valeur, la série E12, le trou et le signal de chaque borne](images/editor-inspector.png)

### Enregistrer

`Ctrl+S` écrit `circuits/<nom>.json` dans le projet ; la première fois, une carte demande le nom du fichier
(`Ctrl+Maj+S` pour un autre nom). **Export** télécharge le JSON. Quitter un circuit modifié ne pose pas de question : il
est gardé en brouillon, qu’un message propose de restaurer. L’historique d’annulation repart à zéro à l’ouverture d’un
circuit.

![La carte qui nomme le fichier à la première sauvegarde](images/editor-save.png)

### Supports

La carte **New** propose les plaques (830, 400 ou 170 points) et les cartes du microcontrôleur choisi, par exemple la
Mega 2560 à côté d’une demi-plaque : les fils partent alors de ses connecteurs. Le support se change dans l’inspecteur de
la puce ou depuis la catégorie **Boards** de la palette.

![L’ATmega2560 sur sa carte, une LED câblée depuis un connecteur](images/editor-supports.png)

### Naviguer

`Ctrl` + molette zoome sur le pointeur, la molette déplace la vue, `H` choisit la main, `F` ajuste au montage et `Maj+F`
à la sélection. `M` donne toute la zone de travail à la plaque (les instruments et la colonne latérale quittent la
fenêtre) et la rend au second appui ; le réglage ne survit pas à la fenêtre.

### Menu contextuel

Dans la fenêtre native, un clic droit sur une pièce ouvre le menu de la fenêtre : Duplicate, Rotate a Quarter Turn,
Copy, Cut, Delete, et pour un fil seul ses couleurs, celle du fil cochée. La pièce pointée devient la sélection si elle
n’en faisait pas partie ; une sélection de plusieurs pièces est gardée. Le menu ne fait que ce que font les touches. Un
clic droit sur la plaque nue ne propose rien, et dans un navigateur le menu reste celui du navigateur.

### Diagnostics

Une pastille signale la pièce en cause et le compteur « N issues » ouvre la liste (`F8`, `Maj+F8`). La bulle dit ce qui
ne va pas et propose, quand une correction existe, de l’appliquer en un clic.

![Une LED sans résistance : la bulle propose d’en insérer une de 220 Ω](images/editor-diagnostics.png)

### Raccourcis

**`?`** ouvre la liste des raccourcis, groupés par usage, avec une recherche (`ui/shortcuts.js`) ; `Échap` la ferme et
rend le focus. `UI-CircuitEditorShortcuts` presse chaque ligne de la liste et vérifie son effet : une ligne ajoutée sans
vérification fait échouer la spec. `circuitEditor.shortcuts` : `open()`, `close()`, `isOpen`, `groups`.

![La liste des raccourcis ouverte par la touche ?](images/editor-shortcuts.png)

Les images de ce guide et l’animation viennent de la fenêtre elle-même (`UI-EditorTour`,
`tests/ui/editor-tour.spec.js`). La CI refait les images et l’animation à chaque exécution et les publie dans
les artefacts `ui-captures-<n>` (un par part de la suite) ; celles du dépôt viennent de `tools/editor-captures.sh` (voir ci-dessous).

### Captures par thème

Chaque histoire de l’éditeur, dans le thème sombre puis dans le thème clair, prise dans la fenêtre elle-même.
`tools/editor-captures.sh` les refait : il lance `UI-EditorCaptures` (`tests/ui/editor-captures.spec.js`, qui prend chaque
image dans les deux thèmes depuis le même état, avec une assertion) ainsi que `UI-Catalog`, `UI-CircuitEditorPalette` et
`UI-CircuitEditorMcuBoard`, puis copie les images dans `docs/images/editor/`. L’animation du câblage est celle du guide
(`images/circuit-editor.gif`, produite par `UI-EditorTour`).

| Histoire | Sombre | Clair |
| --- | --- | --- |
| Le dock, une LED armée au-dessus des trous qu’elle prendra (#124) | ![Le dock, une LED armée au-dessus des trous qu’elle prendra](images/editor/dock-dark.png) | ![Le dock, une LED armée au-dessus des trous qu’elle prendra](images/editor/dock-light.png) |
| L’inspecteur d’une résistance (#122) | ![L’inspecteur d’une résistance](images/editor/inspector-dark.png) | ![L’inspecteur d’une résistance](images/editor/inspector-light.png) |
| Trois pièces sélectionnées ensemble (#120) | ![Trois pièces sélectionnées ensemble](images/editor/multi-select-dark.png) | ![Trois pièces sélectionnées ensemble](images/editor/multi-select-light.png) |
| Un potentiomètre tourné d’un quart de tour (#120) | ![Un potentiomètre tourné d’un quart de tour](images/editor/rotate-dark.png) | ![Un potentiomètre tourné d’un quart de tour](images/editor/rotate-light.png) |
| Un circuit neuf et ses cartes de départ (#126) | ![Un circuit neuf et ses cartes de départ](images/editor/new-dark.png) | ![Un circuit neuf et ses cartes de départ](images/editor/new-light.png) |
| La carte qui nomme le fichier à l’enregistrement (#126) | ![La carte qui nomme le fichier à l’enregistrement](images/editor/save-dark.png) | ![La carte qui nomme le fichier à l’enregistrement](images/editor/save-light.png) |
| Un fil en cours de tracé (#121) | ![Un fil en cours de tracé](images/editor/wire-drawing-dark.png) | ![Un fil en cours de tracé](images/editor/wire-drawing-light.png) |
| Un fil sélectionné, ses couleurs et son inspecteur (#121) | ![Un fil sélectionné, ses couleurs et son inspecteur](images/editor/wire-selected-dark.png) | ![Un fil sélectionné, ses couleurs et son inspecteur](images/editor/wire-selected-light.png) |
| Le signal d’un net sous le pointeur (#121) | ![Le signal d’un net sous le pointeur](images/editor/net-hover-dark.png) | ![Le signal d’un net sous le pointeur](images/editor/net-hover-light.png) |
| Un fil refusé : trop long (#121) | ![Un fil refusé : trop long](images/editor/wire-too-long-dark.png) | ![Un fil refusé : trop long](images/editor/wire-too-long-light.png) |
| La palette du catalogue (#125) | ![La palette du catalogue](images/editor/palette-dark.png) | ![La palette du catalogue](images/editor/palette-light.png) |
| Les aperçus de chaque type du catalogue (#123) | ![Les aperçus de chaque type du catalogue](images/editor/catalog-dark.png) | ![Les aperçus de chaque type du catalogue](images/editor/catalog-light.png) |
| L’ATmega2560 sur sa carte (#130) | ![L’ATmega2560 sur sa carte](images/editor/mega-dark.png) | ![L’ATmega2560 sur sa carte](images/editor/mega-light.png) |
| Une LED sans résistance et sa correction (#135) | ![Une LED sans résistance et sa correction](images/editor/diagnostics-dark.png) | ![Une LED sans résistance et sa correction](images/editor/diagnostics-light.png) |
| La liste des raccourcis (#135) | ![La liste des raccourcis](images/editor/shortcuts-dark.png) | ![La liste des raccourcis](images/editor/shortcuts-light.png) |

## Audit d’accessibilité (WCAG 2.1 AA)

Portée : la vue de l’éditeur, la palette, la liste des raccourcis, la carte New, l’état vide et les panneaux qui les
entourent. Contrastes, noms et tailles relevés sous Chromium (qui n’est pas un moteur de l’application) ; noms,
`tabindex`, atteinte au clavier et contraste des jetons vérifiés sous WebKitGTK par les specs.

| Critère | Constat | Suite |
| --- | --- | --- |
| 1.4.3 Contraste du texte | Sous 4,5 : 1 : drapeaux du CPU, état « running », bouton Live actif, registres modifiés, compte et description de la ligne choisie de la palette, avertissement des diagnostics | Corrigé ; plus aucun échec relevé sur le texte HTML, dans les deux thèmes |
| 1.4.11 Contraste non textuel | Contour de sélection, trous valides et refusés : au moins 3 : 1 sur les fonds de la charte | Vérifié par la spec, deux thèmes |
| 2.1.1 Clavier | Load firmware, Load circuit et Load MCU n’étaient pas atteignables ; `Espace` sur un bouton lançait aussi l’exécution | Corrigé |
| 2.1.1 Clavier | Après **New**, le focus restait sur le bouton et `A` ou les chiffres ne faisaient rien | Corrigé |
| 2.1.2 Pas de piège | Palette et raccourcis retiennent le focus et se quittent par `Échap` | Conforme |
| 2.4.3 Ordre du focus | Un arrêt pour la plaque (`tabindex` tournant), aucun `tabindex` positif | Vérifié par la spec |
| 4.1.2 Nom et rôle | Le moniteur série n’avait ni nom ni rôle | Corrigé ; aucun élément interactif sans nom (spec) |
| 4.1.3 Messages | Éditions et refus annoncés dans une région `aria-live="polite"` | Conforme |
| 2.5.5 Cibles | Moins de 28 px à la souris : onglets, barre des instruments, petits boutons, listes, cases. Au doigt, 44 px incomplets | Corrigé (#200) : 28 px à la souris et 44 px au doigt pour les contrôles HTML, vérifiés par `UI-Accessibility`. Les formes de la plaque, qui suivent le zoom, ne sont pas mesurées |
| 1.4.4 Zoom à 200 % | La plaque n’avait plus aucune hauteur dans la disposition en une colonne | Corrigé (#200) : à 740x480 et 640x480, la taille CSS d’une fenêtre zoomée, la plaque garde 200 px, inspecteur ouvert compris, et chaque contrôle reste atteignable, sur les trois moteurs. `UI-Accessibility` met en page une copie sans scripts de la page dans un cadre de cette taille : ce qui est placé par script (pastille de sélection, messages) n’y est pas mesuré |
| 1.4.10 Redistribution à 320 px | La page défilait de 5 px de côté : le sélecteur de vitesse dépassait | Corrigé (#200), vérifié de la même façon |
| 2.3.3 Mouvement | `prefers-reduced-motion` : fondus de 90 ms au plus | Corrigé pour le retrait et les diagnostics |
| `forced-colors` | Sélection, choix actif, drapeaux, voyants, choix segmentés, interrupteurs et niveaux des broches avaient leur état dans la seule couleur | Corrigé (#200). La CI rejoue la spec dans WebView2 sous un thème à contraste élevé de Windows (`UI-ForcedColors`). WebKit (macOS, Linux) ne force pas les couleurs |
| 1.4.3 Texte en SVG | Repères de la plaque à 3 : 1, `+5 V`, `+` des sondes, sérigraphie de la Mega en thème clair, relais et DS18B20 sous 4,5 : 1 | Corrigé (#200), vérifié par `UI-Accessibility` sur huit circuits et le brochage, dans les deux thèmes. Le fond est celui des formes peintes sous le milieu du texte ; le texte dessiné sur `canvas` (oscilloscope) n’est pas mesuré |
| Lecteur d’écran | Non essayé (Orca, VoiceOver, NVDA) ; la consigne et la grille sont écrites (« Essai avec un lecteur d’écran ») | [#223](https://github.com/ambroise-leclerc/SiliconForge/issues/223) |

## Performance

`UI-CircuitEditorLoad` engendre un circuit de 200 résistances et 300 fils sur une plaque de 400 colonnes.

| Mesure | Budget | Avant | Après |
| --- | --- | --- | --- |
| Ouverture (médiane de 3) | 500 ms | 3 473 ms | 239 à 256 ms |
| Glisser de 20 résistances, travail d’une image (9 sur 10) | 16 ms | non mesuré | 14 à 15 ms |
| Annulation du déplacement, jusqu’au dessin (quartile inférieur de 9 ; médiane de 5 pour les mesures « Avant » et « Après ») | 100 ms | environ 1 550 ms | 50 à 56 ms |

Mesures sous WebKitGTK, sans GPU (Xvfb), sur un Ryzen 9 3900X occupé par d’autres tâches (charge moyenne d’environ 7) ;
sous une charge de 10 à 15, le glisser monte à 17 à 19 ms et la spec échoue. La spec mesure ce que la page fait (script,
styles, mise en page). La cadence, peinture comprise (60 images par seconde), n’est exigée que sur une machine avec GPU
(`tests/ui/measure-frame-period.sh`), comme pour les autres mesures de cadence ; sans GPU, une image sort toutes les 31 à
34 ms sur cette machine ; avec le GPU de la session Wayland (Radeon), 26 à 31 ms : la cible de 17 ms n’y était pas tenue ; après #221 l’image sort toutes les 17 à 19 ms (voir plus haut).

Sous macOS (WKWebView, Mac Apple Silicon, 2026-12-07, deux passages des trois specs qui mesurent la cadence, avec
`frame-period.js`) : le glisser de 20 résistances sort une image toutes les 17 ms (médiane), pour 1 à 2 ms de travail ;
200 composants et la carte Mega aussi ; ouverture en 87 ms et annulation en 46 ms. La cible y est tenue : l’écart ci-dessus
est propre à la peinture de WebKitGTK.

## Durée de la suite d’IHM (#135)

Critère de #135 : la suite complète ne dure pas plus de 20 % de plus qu’avant l’épique (65 à 85 s, soit 102 s au plus).

La CI la répartit sur cinq runners (jobs `linux-ui`), chacun jouant ses specs une à une : chaque spec garde la machine
pour elle, ce que demandent celles qui mesurent le coût d’une image. `.github/scripts/ui_shard.sh` compose les parts à
partir des durées de `ui_durations.txt` (une spec absente compte pour 8 s) ; une spec ajoutée est prise sans rien changer.

Premier passage (PR #209) : étape « Test native UI » de 73 à 102 s selon la part, contre 356 à 446 s en une seule file. Le
critère est tenu sur le temps d’attente de la suite, sans marge sur la part la plus lente. Le temps de machine, lui, ne
baisse pas, et chaque part paie en plus l’installation de ses paquets (94 à 382 s sur ce passage, au gré des miroirs).

Un essai précédent, `ctest -j2` et `-j3` sur un seul runner, avait été écarté : des specs échouaient à chaque passage par
manque de machine.

## Recette (#135)

`UI-CircuitEditorJourney` (`tests/ui/circuit-editor-journey.spec.js`) joue le parcours **par les gestes** (événements de
pointeur et de clavier ; `circuitEditor.edit` n’y sert pas) : nouveau circuit et ses cartes de départ, LED depuis la
palette, résistance depuis le dock, deux fils, 470 dans l’inspecteur, chargement de `blink.hex`, 1 Hz en temps simulé sans
diagnostic, annulation jusqu’à la plaque nue et rétablissement, `Ctrl+S` et réouverture. L’annulation est jouée avant
l’enregistrement, parce que la réouverture vide l’historique. Il est joué à la souris, au clavier seul, puis sur
l’ATmega2560 et sa carte. Les événements étant synthétiques, la spec fait elle-même ce que le navigateur ferait
d’`Entrée` et de `Tab`, et donne le fichier au champ sans le sélecteur du système.

Gestes d’une plaque nue à une LED qui clignote : **1** par la carte de départ, **8** à la main avec la carte de départ
ignorée (la spec échoue au-delà).

La CI joue ces specs sous Linux (WebKitGTK) et rejoue `UI-CircuitEditorJourney` et `UI-Accessibility` sous macOS
(WKWebView) et Windows (WebView2). La suite passe aussi sur un Mac (sans
`UI-TerminalClients`, 2026-12-08), après trois corrections : l’afficheur LCD de `UI-Circuits` (#216), l’aide contextuelle
qui passait sur deux lignes à 1024x640, et `UI-Foundry`, dont le faux agent recompilait dans la seconde même du build
précédent, que le `make` de macOS ne distingue pas. Sous Windows, les
autres specs sont enregistrées mais n’ont pas été passées.

### État des critères

| Critère de #135 | État |
| --- | --- |
| Parcours à la souris, au clavier seul et sur l’ATmega2560, sur les trois plateformes de la CI | Tenu : `UI-CircuitEditorJourney` sous Linux, macOS et Windows |
| Compteur de gestes : un clic, douze au plus à la main | Tenu : 1 et 8 |
| Audit versé ici, chaque écart corrigé ou suivi | Tenu ; reste dans [#200](https://github.com/ambroise-leclerc/SiliconForge/issues/200) l’essai avec un lecteur d’écran |
| Trois vérifications automatiques d’accessibilité | Tenu |
| Seuils de performance sur 200 composants | Tenu pour les seuils de la spec, et les 60 images par seconde pendant le glisser sous WKWebView avec GPU. Sous WebKitGTK avec GPU, 17 à 19 ms par image depuis [#221](https://github.com/ambroise-leclerc/SiliconForge/issues/221) (26 à 31 ms avant) : limite acceptée à 20 ms, « Performance » |
| Panneau des raccourcis complet, chacun vérifié | Tenu |
| Animation du README refaite par la CI | Tenu |
| Grille d’observation dans le dépôt | Tenu (ci-dessous) |
| Specs existantes, et suite pas plus de 20 % plus longue qu’avant l’épique | Tenu en temps d’attente, la suite étant répartie sur cinq runners (« Durée de la suite d’IHM ») |

Hors de ces critères, la recette demande des **essais avec trois personnes** : ils n’ont pas eu lieu, le tableau ci-dessous
est vide.

### Bilan de l’épique (#116)

Chaque point de la proposition de #116 et la story qui le livre.

| Point | Livré par | État |
| --- | --- | --- |
| 1. Tout se manipule, annuler et rétablir, clavier | #119, #120, #127 | Tenu |
| 2. Câblage direct | #121 | Tenu |
| 3. Inspecteur de propriétés | #122 | Tenu |
| 4. Catalogue à deux vitesses (dock, palette, recherche) | #123, #124, #125 | Tenu |
| 5. Catalogue riche, modèle électrique transitoire et non linéaire | #131, #132, #133, #136, #137 | Tenu |
| 6. Partir de zéro, enregistrer, exporter, recharger | #126 | Tenu |
| 7. Interface soignée, circuit vivant, diagnostic en direct | #128, #135 | Tenu ; le premier montage en une minute n’est mesuré que par la spec de parcours (8 gestes), pas par des personnes |
| 8. L’agent édite aussi (MCP) | #134 | Tenu |
| 9. Plusieurs supports, cartes microcontrôleur | #129, #130 | Tenu ; les cartes filles et les formats Uno, Nano, Pico sont reportés (ADR 0013) |
| Objectif de 60 images par seconde sur 200 composants | #135, #221 | Tenu sous WKWebView ; 17 à 19 ms sous WebKitGTK avec GPU, limite acceptée à 20 ms (« Performance ») |

Ce qui demande des personnes n’est pas fait et est suivi par [#223](https://github.com/ambroise-leclerc/SiliconForge/issues/223) : les essais d’utilisabilité de la grille ci-dessous et l’essai avec un lecteur d’écran.

### Éléments flottants

Aucun élément flottant ne recouvre la sélection ni un autre : `UI-CircuitEditorLayout` le vérifie à 720, 1280 et 1920 px
de large, vue ajustée au montage, pour chaque composant, la puce, un fil et un groupe, sur la plaque et sur la carte Mega.
La pastille de la sélection passe à côté de la barre d’outils, de l’annulation et de l’inspecteur, au-dessus de la
sélection ou en dessous. Le dock, quand il la recouvrirait, devient translucide et laisse passer le pointeur ; il redevient
entier quand le clavier y entre ou quand la sélection change. Une exception : une sélection plus large que la place qui
reste à côté de l’inspecteur (la carte Mega entière) passe sous lui. La spec donne à la page ces largeurs et applique les
règles `max-width` correspondantes ; la fenêtre, elle, garde sa taille.

### Essais d’utilisabilité : grille d’observation

Consigne unique : « faites clignoter une LED sur D13 ». Trois personnes qui développent pour l’embarqué et ne connaissent pas SiliconForge ; une issue par problème constaté.

| Personne | Temps jusqu’à la LED qui clignote | Hésitations (où, combien de secondes) | Erreurs (geste, message vu) | Chemin pris (carte de départ, palette, dock) | Issue ouverte |
| --- | --- | --- | --- | --- | --- |
| 1 | 59 s (Claude Code, Haiku 5.5) | non consignées | erreur de compilation du bac à sable : `apply-seccomp … Permission denied` | agent de l’onglet Terminal | [#229](https://github.com/ambroise-leclerc/SiliconForge/issues/229) |
| 2 | 57 s (OpenCode, Qwen 3.8 local) | non consignées | erreur de compilation du bac à sable | agent de l’onglet Terminal | [#229](https://github.com/ambroise-leclerc/SiliconForge/issues/229) |
| 3 | 34 s (Claude Code, Sonnet 5.5) | non consignées | erreur de compilation du bac à sable | agent de l’onglet Terminal | [#229](https://github.com/ambroise-leclerc/SiliconForge/issues/229) |

L’erreur de compilation des deux essais avec Claude Code est corrigée (#229) : la fenêtre désactive son bac à sable quand
il ne peut pas démarrer ([terminal](TERMINAL.md#écritures-hors-du-projet)). Celle de l’essai avec OpenCode, qui n’a pas ce bac à
sable, n’est pas expliquée par ce correctif. Les essais n’ont pas été refaits depuis.

Temps médian : 57 s, sous la minute visée. Les trois essais ont réussi. La personne a demandé la LED à un agent de l’onglet **Terminal** (Claude Code ou OpenCode) plutôt que de poser les composants à la main ; la colonne « chemin » ne distingue donc pas la carte de départ, la palette ni le dock. Reste à faire avec des personnes qui montent à la main, et avec un lecteur d’écran (#223).

### Essai avec un lecteur d’écran : consigne et grille (#223)

Aucun essai n’a eu lieu : `UI-Accessibility` vérifie les noms accessibles, la région `aria-live` et l’ordre du focus, il ne les écoute pas. Cette section est la consigne ; la grille est vide.

**Matériel.** Orca (Linux, `orca` dans une session GNOME), VoiceOver (macOS) ou NVDA (Windows), au moins un des trois. Une personne qui utilise déjà un lecteur d’écran, de préférence ; sinon la personne qui fait l’essai dit si elle l’a déjà utilisé. Fenêtre native, sans agent ni souris : tout se fait au clavier et à l’écoute.

**Consigne unique** : « Sans regarder l’écran, partez d’une plaque nue avec un ATmega328P et faites clignoter une LED sur D13. » Chronométrer jusqu’à ce que la personne dise entendre ou lire que la LED clignote (l’horloge simulée avance, la broche D13 change de niveau). Arrêter à 10 minutes. Ne pas aider : noter le moment, et dire seulement « continuez » ; si la personne est bloquée plus de 60 s, l’indiquer comme blocage et donner l’indice minimal.

**Étapes à observer**, avec ce que la documentation promet d’entendre. Dans chaque case de la grille, noter ce qui a **réellement** été annoncé, mot pour mot, et l’écart avec la colonne de gauche.

| Étape | Ce qui doit être annoncé |
| --- | --- |
| 1. Plaque nue (**New**, puce ATmega328P) | Le nom de la commande, puis l’état vide ; le focus arrive sur la plaque ou l’état vide, pas sur la page |
| 2. Ouvrir le catalogue (`A` ou `Ctrl+K`) | Une boîte de recherche nommée ; `Échap` la ferme et rend le focus |
| 3. Chercher « led », choisir la LED, la poser (`1` à `9` arme le composant, sinon le catalogue) | « LED led-1 placed on … » dans la région `aria-live` ; un refus est dit avec son trou (« Hole e6 is taken by r-d13. Drop on a free hole. ») |
| 4. Poser la résistance de 220 Ω et la câbler à D13, puis la LED à la masse (outil Wire, `W`) | Chaque fil annoncé ; le nom de chaque composant lit son type, son id et ses trous (« Resistor r-d13, 220 Ω, from h19 to h24 ») |
| 5. Lire les diagnostics | Une LED sans résistance est signalée avec sa correction ; l’icône n’est pas la seule information |
| 6. Charger le firmware et lancer (`Espace`) | L’état passe à « running » de façon audible ; le temps simulé avance |
| 7. Vérifier que la LED clignote | La personne trouve par elle-même où lire l’état de D13 (onglet **Pins** ou brochage) |

**Grille.**

| Étape | Annonce entendue | Écart avec l’attendu | Blocage (s) | Issue ouverte |
| --- | --- | --- | --- | --- |
| 1 | | | | |
| 2 | | | | |
| 3 | | | | |
| 4 | | | | |
| 5 | | | | |
| 6 | | | | |
| 7 | | | | |

Consigner aussi : lecteur et version, système, noms des composants jugés incompréhensibles, éléments atteints sans être annoncés, éléments annoncés mais inutiles (bruit), temps total. **Une issue par écart**, avec l’étape et ce qui a été entendu. Le critère de #223 est rempli quand la grille est remplie et que chaque écart est corrigé ou suivi par une issue.

## Composants à protocole (#133)

Le catalogue compte six pièces de plus : le registre à décalage 74HC595 (Logic), le servomoteur (Outputs / Motion), le module relais (Outputs / Motion), le ruban WS2812B (Opto / LEDs), le DS18B20 et le LM75 (Inputs / Sensors). Le servo et le ruban se dessinent sur une plaque flottante qu’on tire hors de la plaque d’essai, comme l’afficheur LCD ; le palonnier du servo suit l’angle du modèle et saute à la consigne avec `prefers-reduced-motion`. Le 74HC595 nomme ses broches au zoom, le module relais bleu montre son contact et un bref éclat à chaque basculement, chaque LED du ruban a un halo et suit une courbe perceptive. Les deux capteurs de température se règlent comme la thermistance : curseur au-dessus du composant sélectionné, flèches, molette (0,5 °C, 5 °C avec Maj) ou curseur de l’inspecteur. Le détail des modèles et de leurs limites est dans [CIRCUITS.md](CIRCUITS.md#composants-à-protocole-133).
