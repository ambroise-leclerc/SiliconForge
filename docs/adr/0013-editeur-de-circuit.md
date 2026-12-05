# ADR 0013 — L’éditeur de circuit : opérations, historique, supports et catalogue

- Statut : proposée
- Date : 2026-12-01
- Épique : [#116](https://github.com/ambroise-leclerc/SiliconForge/issues/116) (stories #117 à #137)

## Contexte

L’[ADR 0005](0005-composants-et-circuits.md) a posé le format : un composant est un répertoire `components/<type>/`,
un circuit un fichier `circuits/<nom>.json`, et le modèle électrique est en C++. Depuis, la vue Breadboard permet de
déplacer les dipôles (`circuit::move`, `sf.component.move`), et rien d’autre : un montage se crée en écrivant du JSON.

L’épique #116 veut un éditeur complet : partir d’une plaque nue, poser les composants d’un catalogue, les câbler, les
régler, enregistrer. Ce que le code permet aujourd’hui, vérifié dans les sources :

- **Une seule opération d’édition.** `circuit::move` (`include/siliconforge/circuit/Description.hpp`) rend le circuit
  validé avec des bornes déplacées. `WebBridge::moveComponent` l’applique : il garde les états réglés à la main,
  détache le circuit, le rebranche (`plug`), restaure les états, et remet l’ancienne description en cas d’échec.
- **Les schémas sont fermés.** `schemas/circuit.schema.json` et `schemas/component.schema.json` portent
  `formatVersion: 1` et `additionalProperties: false` : tout champ nouveau passe par le schéma.
- **Un fil n’a pas d’identité.** `"wire-3"` désigne le troisième fil du tableau `wires` : supprimer le deuxième
  renomme le troisième.
- **Un seul support.** `board.type` vaut `breadboard`, la puce est enfichée à cheval sur la rainure (`chip.column`).
  L’ATmega2560 (`TQFP100`) et l’ATtiny424 (`SOIC14`) y figurent « sur un adaptateur » implicite : leurs broches sont
  enfichées comme celles d’un boîtier DIP. Un trou suit le motif `^([a-j]|[TB][+-])[1-9][0-9]{0,2}$`, et la
  géométrie de la plaque est en dur dans `ui/breadboard.js` (`rowY`, `railY`) comme dans `circuit::Hole`.
- **Le catalogue n’existe pas.** Un type ne porte que `name` et `description` : rien ne permet de le ranger ni de le
  chercher. `circuit::Library` connaît les types embarqués.
- **Le modèle électrique est résistif et logique** (`src/circuit/Circuit.cpp`) : analyse nodale dense, sources
  idéales, LED à seuil, et chaque solution mémorisée par état des sorties du microcontrôleur. Un condensateur n’y
  filtrerait rien et un transistor n’y serait qu’un interrupteur.
- **Plusieurs acteurs éditent le même circuit.** La personne dans la fenêtre, l’agent par MCP
  ([ADR 0011](0011-agent-mcp.md)), et en mode SaaS plusieurs navigateurs sur la même session
  ([ADR 0012](0012-double-nature-et-mode-saas.md)).

Les stories de l’épique sont écrites pour être réalisées indépendamment. Elles doivent partager les mêmes réponses
aux questions qui les traversent : qui valide une édition, où vit l’historique, comment le format évolue, comment un
microcontrôleur qui ne tient pas sur la plaque est accueilli. Cet ADR les fixe.

## Décision

### 1. Une édition est une opération JSON appliquée en C++

```cpp
[[nodiscard]] std::expected<Edited, EditError>
apply(nlohmann::json circuit, const nlohmann::json& operation, const Library& library = Library::builtin());
```

`circuit::apply` rend le circuit **validé** et les identifiants qu’elle a créés, ou une erreur localisée : le pointeur
JSON de la faute et la règle enfreinte, comme `validateCircuit`. Elle ne lève pas d’exception pour une opération mal
formée.

| Opération | Effet |
| --- | --- |
| `add` | Ajoute un composant ; les propriétés absentes prennent la valeur par défaut du type |
| `remove` | Supprime des composants et des fils |
| `move` | Déplace des bornes, comme `circuit::move` |
| `rotate` | Tourne par quarts de tour |
| `setProperty` | Règle une propriété d’un composant, ou la couleur d’un fil |
| `rename` | Change l’identifiant d’un composant |
| `addWire` | Ajoute un fil |
| `setChip`, `setBoard` | Déplacent la puce, changent de microcontrôleur ou de support |
| `batch` | Applique plusieurs opérations |

Un `batch` est **atomique** et n’est **validé que dans son état final**. C’est ce qui permet de déplacer un groupe
dont les membres échangent leurs trous, ou de coller un fragment dont les fils arrivent sur des composants du même
fragment : les états intermédiaires seraient invalides.

`circuit::move` reste, avec sa signature, exprimée par `apply`. L’opération est validée par un schéma
(`schemas/circuit-operation.schema.json`) avant d’être appliquée. `rename` ne figurait pas dans la liste initiale de
la story #117 : elle vient de l’inspecteur (#122), parce que les scénarios de banc désignent les composants par leur
identifiant.

### 2. La page ne modifie jamais le circuit elle-même

La page **prédit** la validité d’un geste pour guider la main (trous verts ou rouges, accrochage), envoie
l’opération, puis redessine d’après le circuit rendu par le C++. Le verdict du C++ fait foi : un refus ramène l’objet
à sa place.

La prédiction peut se tromper sans conséquence : elle n’écrit rien. Les règles de placement restent donc en un seul
endroit qui compte, `validateCircuit`, que voient aussi le banc, la ligne de commande et l’agent.

### 3. L’historique vit en C++, par session

`WebBridge` garde une pile bornée de **200 descriptions validées**. Annuler remet la description précédente et la
rebranche, comme une édition.

- Un instantané plutôt qu’une opération inverse : une description fait quelques kilo-octets, et un instantané ne peut
  pas diverger de ce qu’il annule.
- La personne, l’agent et tous les navigateurs d’une session partagent le même annuler/rétablir.
- Une édition après une annulation vide la pile de rétablissement. Charger un circuit, en créer un ou en choisir un
  autre vide l’historique.
- L’état poussé à la page porte `canUndo` et `canRedo`, à côté de `circuitRevision`.
- L’historique n’est pas persisté : il ne survit pas à l’arrêt du processus ni, en mode SaaS, à celui de l’instance.
  Le circuit, lui, l’est déjà.

### 4. Identifiants

- Un composant ajouté sans identifiant reçoit `<type>-<n>`, avec le plus petit `n` libre.
- Un fil gagne un `id` facultatif dans le schéma. À la lecture, un fil sans `id` reçoit `wire-<rang>` ; il le garde
  ensuite, même quand un autre fil est supprimé. `sf.component.move("wire-3", …)` continue donc de fonctionner sur un
  fichier existant.
- Un identifiant est unique dans le circuit, composants et fils confondus. Un fichier existant peut pourtant porter
  un composant nommé `wire-1`, et un fichier écrit par l’éditeur des fils avec et sans `id`. L’attribution à la
  lecture est donc : les identifiants explicites (composants et fils) sont réservés d’abord ; puis chaque fil sans
  `id`, dans l’ordre du tableau, reçoit `wire-<rang>` s’il est libre, sinon le plus petit `wire-<n>` libre avec `n`
  supérieur au nombre de fils, pour ne pas décaler les fils suivants. Deux identifiants explicites égaux sont une
  erreur de validation, localisée sur le second.
- Dans ce cas de collision, `wire-1` désigne le composant, comme aujourd’hui : `circuit::move` cherche déjà un
  composant de ce nom avant d’y lire un rang de fil. Le fil du premier rang n’est alors atteignable que par son
  nouvel identifiant, donné par le circuit servi à la page.

### 5. Le format reste en version 1, par ajouts facultatifs

Tout fichier existant reste valide sans modification, et se lit comme avant. Les ajouts :

| Fichier | Ajout | Story |
| --- | --- | --- |
| `component.json` | `catalog` : catégorie, mots-clés, rang parmi les courants, pose de référence, variantes | #123 |
| `component.json` | `footprint.rotatable` | #120 |
| circuit | `id` sur un fil | #118 |
| circuit | `rotation` (0, 90, 180, 270) sur un composant à empreinte `fixed` | #120 |
| circuit | `board.layout`, `board.rails`, `board.railSplit` ; `board` devient facultatif | #129, #130 |
| circuit | `chip.board`, `chip.at` | #129, #130 |
| circuit | points de connexion `@<nom>` partout où un trou est accepté | #129 |
| `mcus/*.json` | `electrical` : seuils d’entrée, résistance de sortie des broches | #136, #137 |

`formatVersion` ne change pas : il dirait qu’un ancien fichier n’est plus lisible, ce qui est faux. L’inverse n’est
pas garanti : **un fichier écrit par l’éditeur n’est pas relu par un binaire antérieur**, qui refuse les champs qu’il
ne connaît pas.

### 6. Édition à chaud

Toute opération reconstruit le modèle électrique **sans arrêter l’émulation**, par la séquence que `moveComponent`
suit déjà, généralisée : garder les états réglés par l’utilisateur (bouton tenu, position d’un potentiomètre,
réglages d’un générateur) et les sondes dont le point existe encore, rebrancher, restaurer.

Seul un changement de microcontrôleur ou de support provoque un reset : la puce n’est plus la même, ou plus au même
endroit.

### 7. Supports

Un circuit a une **plaque d’essai facultative** (`board`, inchangé) et une **puce**, qui est :

- soit enfichée dans la plaque (`chip.column`, inchangé) ;
- soit portée par une **carte** (`chip.board`), décrite dans `boards/<id>/board.json`, validée par
  `schemas/board.schema.json` et dessinée par `boards/<id>/render.js`, comme un composant.

Une carte nomme les microcontrôleurs qu’elle porte, ses points de connexion (reliés à une broche du boîtier ou à un
potentiel fixe) et ses composants embarqués. Elle est :

- **enfichable** (`mount: "plug-in"`) : ses points occupent des trous de la plaque à partir de `chip.column`. C’est
  l’adaptateur d’un boîtier CMS, ou une carte au format Nano ;
- **autonome** (`mount: "standalone"`) : posée à côté de la plaque à la position `chip.at`, reliée par des fils. C’est
  une carte au format Uno ou Mega.

Un **point de connexion** d’une carte se note `@<nom>` (`@D13`, `@5V`, `@GND`), partout où un trou est accepté. Les
trous gardent leur notation (`e6`, `T+12`). Il n’y a qu’une carte par circuit : le nom suffit, sans préfixe.

En C++ comme dans la page, l’éditeur, le câblage et le modèle électrique travaillent sur des **points de connexion
nommés**, fournis par le support. Aucune coordonnée de plaque ne reste en dur hors du module qui dessine le support.

Mise en œuvre de la carte autonome (#130) : `chip.at` est en pas de trou ; les points sont des nœuds du modèle après les
rails (`5V` et `GND` y sont reliés, `3V3` imposé, les alias `sameAs` partagent un nœud, les points `internal` ne se
câblent pas) ; un point reçoit un seul fil ; la plaque devient facultative ; les composants embarqués `board:<id>` sont
des composants ordinaires du modèle.

Les circuits existants de l’ATmega2560 et de l’ATtiny424, sans `chip.board`, gardent leur adaptateur implicite. Il
n’est plus proposé à la création d’un circuit.

### 8. Fidélité du modèle électrique

Le modèle « logique et résistif » de l’ADR 0005 est enrichi dans cette épique, pour que les nouveaux composants se
comportent comme sur l’établi :

- **régime transitoire** (#136) : condensateurs et inductances par modèle compagnon, intégration par Euler
  implicite, temps de réponse des capteurs, rebond des contacts ;
- **semi-conducteurs non linéaires** (#137) : diodes et LED par l’équation de Shockley, transistors bipolaires et
  MOSFET, résolution par Newton-Raphson ; broches du microcontrôleur avec leur résistance de sortie et leurs limites
  de courant.

Il reste un modèle de montage sur plaque d’essai, pas un simulateur SPICE généraliste :

- il est **piloté par événements** et s’endort en régime établi ;
- un circuit qui n’emploie ni élément à mémoire ni élément non linéaire **ne change pas de chemin de code** et ne
  coûte rien de plus : la mémoire des solutions de l’ADR 0005 continue de servir ;
- le système reste dense ;
- les propriétés exposées sont celles d’une fiche technique (`forwardVoltage`, `gain`, `threshold`), pas des
  paramètres SPICE.

Chaque composant documente ce qu’il ne simule pas. Les stories #136 et #137 complètent la section
[Modèle électrique](#modèle-électrique) avec la méthode et les limites constatées.

### 9. Catalogue

Le catalogue est **construit** à partir de `components/` et de `boards/` : ajouter un répertoire suffit à faire
apparaître un composant, rangé et cherchable. `circuit::Library::catalog()` le rend, `sf.catalog()` le sert.

- Les catégories sont une liste ordonnée, dans `components/catalog.json`.
- Les **vignettes** sont dessinées par le `render.js` du composant, sur sa pose de référence : il n’y a pas d’image à
  maintenir, et une vignette peut montrer un état (la LED allumée).
- Un type sans `catalog` reste valide et trouvable, dans une catégorie « non classé » qu’un test signale.

## Modèle électrique

Ce que la décision 8 a livré, story par story.

### Régime transitoire (#136)

- **Éléments à mémoire.** `capacitor` (`capacitance`, `esr`), `inductor` (`inductance`, `resistance` du bobinage) et
  `first-order`, une valeur (`value`) qui rejoint sa consigne (`target`) avec une constante de temps (`timeConstant`),
  pour le temps de réponse d’un capteur ou l’inertie d’un moteur. Ce qu’ils portent (tension d’un condensateur, courant
  d’une inductance, valeur) revient à la valeur par défaut de l’état par `restart()`, est rendu dans l’état du composant
  (`voltage`, `current`, `charge`) et survit à une édition qui reconstruit le modèle (`Circuit::memory`, `remember`).
- **Euler implicite, par modèle compagnon.** Un condensateur est son ESR en série avec `h / C`, derrière la tension
  qu’il portait ; une inductance, une conductance `h / (L + R·h)` avec le courant qu’elle portait ; un élément du premier
  ordre suit l’exponentielle exacte. La méthode est inconditionnellement stable et n’oscille pas sur un front raide.
- **Piloté par événements.** Quand une source change (front d’une broche, pas d’un générateur, réglage, sonde), la
  mémoire rejoint d’abord cet instant sous les sources d’avant, par un pas de la durée écoulée, puis le changement
  s’applique : la solution de l’instant est celle d’un pas nul. Entre deux événements, le modèle planifie ses propres pas
  sur l’horloge du microcontrôleur, par le mécanisme du générateur. Une entrée analogique qui échantillonne (ADC) amène
  d’abord le modèle à son instant (`Pin::sample`).
- **Le pas** vaut un quarantième de la plus petite constante de temps, borné entre 16 cycles et 1 ms de temps simulé.
  La constante de temps de chaque élément est estimée à l’assemblage : la résistance vue entre ses bornes se lit sur la
  matrice factorisée, les autres condensateurs en court-circuit (derrière leur ESR) et les autres inductances ouvertes,
  pour estimer le mode le plus rapide auquel l’élément prend part ; des condensateurs en parallèle comptent pour un.
  Ouvrir les autres condensateurs aurait laissé deux condensateurs en série à la seule fuite du net qui les sépare, et
  donné des pas de 1 ms à un circuit rapide. Un quarantième et non le vingtième de la story : à un
  vingtième, l’Euler implicite s’écarte de 2,4 % de l’exponentielle après une constante de temps, au-delà des 2 %
  demandés pour une décharge ; à un quarantième, de 1,2 %.
- **Instantané.** Une constante de temps sous 320 cycles (vingt pas de 16 cycles) est trop courte pour l’horloge :
  l’élément est intégré à chaque résolution, l’instant présent compris, sur mille fois la plus longue de ces constantes
  de temps, ce qui l’établit à 0,1 % près ; un élément du premier ordre est à sa consigne. Ces éléments partagent ce pas :
  deux condensateurs rapides en série se partagent encore la tension selon leurs capacités, ce qu’un régime établi à
  condensateurs ouverts ne ferait pas. Le circuit le signale
  par un avertissement localisé (`/components/3: time constant 1.2 µs is below what this clock can step`,
  `Circuit::warnings()` et `warnings` de la vue), sauf pour un élément tenu par deux sources : une alimentation à limite
  de courant voit alors son courant d’appel, et passe en courant constant.
- **Repos.** Quand ce qui reste à parcourir, la variation d’un pas multipliée par le nombre de pas dans une constante de
  temps (quarante au plus), est sous 1 mV (1 µA pour une inductance), sans source qui change, le modèle cesse de
  planifier des pas jusqu’au prochain événement. La règle de la story, « moins de 1 mV par pas », endormait un
  condensateur de 100 ms à 2 % de sa charge, le pas étant plafonné à 1 ms. Bouger lentement n’est pas encore le repos :
  un circuit LC passe lentement par ses extrema, un condensateur de 1 F derrière 10 kΩ ne bouge que de 0,5 µV par pas.
  Le modèle compare donc aussi la mémoire au régime établi des sources présentes, et ne s’arrête que s’il y est. Ce
  régime est atteint par un seul pas d’Euler implicite mille fois plus long que la plus lente constante de temps : des
  condensateurs en série s’y partagent la charge comme ils le feraient, une inductance n’y est plus que son bobinage.
  Un condensateur que seule la fuite des nets atteint (plus d’un gigaohm, un condensateur flottant) n’a pas de régime
  établi : il est au repos quand il ne bouge plus (moins du centième de la tolérance par pas). Un condensateur entre deux rails (découplage) ne passe même pas par ce chemin : les rails
  le tiennent.
- **Coût.** Un circuit sans élément à mémoire, ou dont les seuls sont entre deux rails, garde la mémoire des solutions
  de l’ADR 0005 : pas un pas, pas une résolution de plus. Les autres résolvent à chaque événement et à chaque pas ; la
  factorisation LU de la matrice est mémorisée par matrice (donc par topologie, pas et état des éléments à seuil), 256 au
  plus, et un pas ne coûte qu’une substitution. Les mesures sont dans `docs/benchmarks/circuit-transient.json`.
- **Entrées numériques.** Les seuils `VIL` et `VIH` de la fiche technique, avec hystérésis, viennent de la description
  du microcontrôleur (`inputThresholds` : 0,3 et 0,6 Vcc pour l’ATmega328P ; la moitié de Vcc sans ce champ, comme
  avant). Quand la pente du dernier pas fait franchir un seuil avant le pas suivant, le modèle planifie un pas à
  l’instant estimé : une rampe lente donne un seul front, daté au cycle près.

### Semi-conducteurs non linéaires (#137)

- **Newton-Raphson sur le système nodal.** Chaque jonction et chaque transistor est linéarisé à son point de
  fonctionnement (conductance dynamique et source de courant : le modèle compagnon), le système est résolu, puis le
  point de fonctionnement passe aux nouvelles tensions. La solution précédente sert de départ. Un circuit sans élément
  non linéaire se résout en une seule itération, comme avant : la mémoire des solutions et la factorisation du régime
  transitoire servent encore (une matrice qui change à chaque itération n’est pas mémorisée).
- **Robustesse.** La progression de la tension d’une jonction est limitée comme dans SPICE (`pnjlim` : au-delà de la
  tension critique, le pas devient logarithmique), l’exponentielle se prolonge par sa tangente au-delà de 100 (aucun
  débordement), une conductance `gmin` de 1 pS est en parallèle de chaque jonction. Convergence à 1 µV et 1 nA, 50
  itérations au plus. Sinon : une seconde tentative par **gmin stepping** (`gmin` est porté à 1 mS puis ramené à 1 pS par
  paliers de deux décades, puis directement à 1 pS), puis, si elle échoue aussi, la dernière solution est gardée et le diagnostic `not-converged` nomme les
  composants en cause. Jamais d’exception ; une solution qui n’est pas un nombre est écartée.
- **Éléments.** `led` et `diode` : équation de Shockley `I = Is (exp(V / nVt) − 1)` avec résistance série, résolue
  localement (Newton sur la tension interne, monotone). `Is` se déduit du `forwardVoltage` donné à `nominalCurrent` :
  `Is = I / (exp((Vf − I·Rs) / nVt) − 1)`, où `Rs` est ramenée à 30 % de `Vf / I` au plus (une pièce de puissance garde un vrai courant de saturation) et la tension interne `Vf − I·Rs` plancher à 0,05 V. Familles : LED n = 1,8 et Rs = 10 Ω ; silicium n = 1, Rs = 0,5 Ω ;
  Schottky n = 1,05, Rs = 0,2 Ω ; Zener : branche inverse décalée qui conduit 5 mA à `breakdownVoltage`, Rs = 5 Ω.
  `bjt` : modèle de transport d’Ebers-Moll (`gain` βF, `reverseGain` βR, `saturationCurrent` Is, `polarity`), le
  blocage, le régime linéaire et la saturation (`VCE(sat)`) en découlent. `mosfet` : niveau 1 de Shichman-Hodges
  (`threshold`, `transconductance` K : courant de saturation K/2·(Vgs − Vth)²), zone ohmique symétrique, diode de
  structure de la source au drain.
- **Broches du microcontrôleur.** Une sortie est son rail derrière une résistance de sortie (champ `electrical` de
  `mcus/*.json`, 25 Ω par défaut ; pentes des courbes « Pin Driver Strength » des fiches, citées dans `docs/CIRCUITS.md`) : plus de source idéale, plus de net fixé. Le courant de chaque broche est calculé
  (`Circuit::pinCurrent`, `pin-overcurrent`). Un **court-circuit** est un courant au-delà de la limite absolue de la
  broche (40 mA) alors qu’un rail, une sonde ou une autre sortie tient le même net à une autre tension (une alimentation réglable en tension n'entre pas dans ce test : le courant de la broche est alors signalé par `pin-overcurrent`) : deux sorties opposées reliées
  directement donnent environ 100 mA et sont signalées, par 1 kΩ non. Une LED sans résistance sur une broche est en
  surcharge (91 mA d'après ngspice, `overdriven`), pas en court-circuit. Les entrées ont leurs **diodes de protection** vers les
  rails, ajoutées à la résolution seulement quand la tension d’une entrée dépasse un rail de 0,4 V (pas quand une source idéale tient le net de la broche : sa tension est imposée et le courant des diodes n'est pas calculé) : 9 V à travers
  10 kΩ se lit un seuil de diode au-dessus du rail. Les rails de la plaque et l’alimentation de laboratoire restent des
  sources idéales.
- **Références.** `tests/fixtures/spice/<montage>.cir` et `.json` : seize montages (LED et résistance, diode en
  inverse et en direct, Zener, émetteur commun NPN et PNP en commutation, NPN en linéaire, miroir de courant, MOSFET en commutation
  et en saturation, pont en H, sortie chargée par une LED rouge ou verte avec résistance, ou sans, deux sorties opposées, écrêtage d’une
  entrée) dont les points de fonctionnement viennent de ngspice 47. `tools/spice/generate.py` les régénère ; ngspice
  n’est pas une dépendance de la construction ni de la CI. Les tests comparent à 2 % (1 mV ou 1 µA près en absolu).

Limites : pas de capacités de jonction ni de temps de commutation, pas d’effet Early ni de modulation de longueur de
canal, pas de dépendance à la température (toutes les jonctions sont à 300 K), pas de claquage de la jonction
base-émetteur, pas d’amplificateur opérationnel ni de circuit analogique intégré, pas d’import de modèle SPICE.

Limites constatées : pas de couplage magnétique, pas de ligne de transmission, pas de bruit, pas d’effet de la
température sur les composants. L’estimation des constantes de temps ignore la période propre d’un circuit LC, et
l’Euler implicite amortit une oscillation plus vite que l’établi : un LC sonne moins longtemps qu’en vrai. Sans
microcontrôleur, le temps ne passe pas : un circuit non branché reste à
son état initial.

## Conséquences

- **Une seule porte d’entrée pour toute édition.** La fenêtre, l’agent, le banc et les tests passent par
  `circuit::apply`. Une règle de placement ajoutée en C++ s’applique partout, et une édition se teste sans interface.
- **Aller-retour par geste.** Chaque geste coûte un appel au C++ et une reconstruction du modèle, comme un
  déplacement aujourd’hui. La page anime le geste sans attendre le verdict, et un refus se voit comme un retour à la
  place d’origine. Ce coût n’a pas été mesuré sur un grand montage : la story de recette (#135) le mesure sur un
  circuit de 200 composants, avec un seuil.
- **La page doit redessiner par différence.** La vue Breadboard est aujourd’hui reconstruite après chaque déplacement.
  Avec un historique et des éditions fréquentes, elle compare l’ancien et le nouveau circuit et ne redessine que ce
  qui a changé (#119).
- **Un historique partagé surprend parfois.** `Ctrl+Z` annule la dernière édition de la session, y compris celle de
  l’agent ou d’un autre navigateur. C’est voulu : il n’y a qu’un montage. Le panneau d’activité de l’agent montre qui
  a fait quoi (#134).
- **Compatibilité à sens unique.** Les fichiers existants se lisent ; les fichiers enregistrés par l’éditeur demandent
  un binaire qui connaît les champs ajoutés.
- **Deux façons de porter une puce.** `chip.column` et `chip.board` coexistent, et l’adaptateur implicite reste pour
  les fichiers existants. `Circuit::attach` a donc deux chemins tant que ces fichiers existent.
- **Le modèle électrique change de nature.** Les valeurs numériques des circuits existants bougent avec #137 (le
  courant d’une LED n’est plus exactement `(V − Vf) / R`). La story impose de justifier chaque valeur attendue
  modifiée. La phrase de l’ADR 0005, « le modèle électrique reste volontairement simple », ne vaut plus au-delà de
  cette épique.
- **Un nouveau répertoire embarqué.** `boards/` s’ajoute à `components/`, `circuits/`, `mcus/` et `schemas/` dans ce
  que CMake embarque.

## Alternatives écartées

- **Éditer le circuit dans la page et envoyer la description entière** (`sf.loadCircuit` à chaque geste). C’est le
  plus court à écrire. Mais les règles de placement seraient réécrites en JavaScript pour que le geste soit fluide,
  puis divergeraient de `validateCircuit` ; deux navigateurs d’une session s’écraseraient l’un l’autre ; et l’agent
  n’aurait pas d’opération à appeler.
- **Un historique dans la page** (décision 3). Plus simple, et chaque personne aurait son propre annuler. Mais
  l’agent édite par MCP sans passer par la page, et deux pages d’une même session auraient deux historiques d’un seul
  circuit : annuler dans l’une remettrait un état que l’autre a déjà dépassé.
- **Un historique d’opérations inverses** (décision 3). Il occupe moins de mémoire, mais chaque opération doit alors
  avoir une inverse exacte, y compris `batch`, `remove` (qui doit retrouver le rang et l’identifiant de ce qu’elle
  supprime) et `setBoard`. Deux cents instantanés de quelques kilo-octets ne justifient pas ce risque.
- **Passer à `formatVersion: 2`** (décision 5). Ce serait honnête sur la compatibilité montante, mais cela obligerait
  à migrer ou à lire en double tous les circuits et composants existants, ceux du dépôt comme ceux des utilisateurs,
  pour des ajouts qui sont tous facultatifs. Une version 2 se justifiera le jour où un champ changera de sens.
- **Lever `additionalProperties: false`** pour accepter les champs inconnus (décision 5). Un binaire antérieur lirait
  alors les nouveaux fichiers, en ignorant silencieusement une rotation ou une carte : il dessinerait et simulerait
  un autre circuit que celui qui a été enregistré. Un refus clair vaut mieux.
- **Garder l’adaptateur implicite pour tout boîtier** (décision 7). C’est l’état actuel, et il suffit pour 14 broches.
  À 100 broches, la puce occupe cinquante colonnes d’une plaque qu’aucun montage réel ne reçoit, et la carte que les
  développeurs ont sur leur bureau (ses noms `D13`, `A0`, sa LED embarquée) n’existe pas.
- **Faire de la carte un composant comme un autre** (décision 7), posé par l’opération `add`. Séduisant : pas de
  notion nouvelle. Mais une carte porte la puce, ce qui la lie au choix du microcontrôleur, au reset et à
  `Circuit::attach` ; et ses points ne sont pas des bornes posées sur des trous, ce sont des endroits où l’on branche.
  La traiter comme un support garde les composants simples.
- **Préfixer les points par le nom du support** (`mega.D13`, `bb.e6`) (décision 7). Nécessaire avec plusieurs cartes
  ou plusieurs plaques, que cette épique ne prévoit pas. Cela changerait la notation de tous les circuits existants.
  `@<nom>` laisse la place à un préfixe plus tard (`@mega.D13`).
- **Une plaque décrite elle aussi par un fichier** (décision 7). La plaque d’essai est régulière : trois paramètres
  (`columns`, `layout`, `rails`) la décrivent entièrement. Un fichier par format n’apporterait que des tableaux de
  trous à maintenir.
- **Intégrer un simulateur SPICE** (ngspice) (décision 8). L’ADR 0005 l’écartait pour sa lenteur face à une émulation
  à plus de 100 MHz, et cela reste vrai : un pas de temps fixe, sans mémoire des solutions, pour des montages dont la
  plupart des nœuds sont logiques. ngspice sert ici de **référence** : ses résultats sur une dizaine de montages
  canoniques sont versés dans le dépôt et comparés par les tests, sans qu’il devienne une dépendance.
- **La méthode des trapèzes** (#136). Elle est d’ordre deux, plus précise que l’Euler implicite à pas égal. Mais elle
  n’amortit pas les modes rapides : sur un front raide (une sortie qui bascule sur un condensateur), la tension oscille
  d’un pas à l’autre autour de la vraie courbe, ce qu’aucun montage ne montre sur l’établi. Un pas plus fin rend à
  l’Euler implicite la précision qui lui manque.
- **Garder le modèle résistif et livrer des composants approximatifs** (décision 8). C’était la première rédaction de
  la story #117. Un condensateur qui ne filtre pas et un transistor sans régime linéaire donnent des montages qui
  fonctionnent en simulation et pas sur l’établi, ou l’inverse : c’est le contraire de ce que le banc promet.
- **Des images pour les vignettes du catalogue** (décision 9). Plus libres graphiquement, mais une image par
  composant, par thème et par variante, à tenir à jour avec le rendu. Le `render.js` existe déjà et montre l’état.

## Questions closes

Les questions ouvertes de l’épique #116 trouvent ici leur réponse :

| Question | Réponse |
| --- | --- |
| Où vit l’historique d’annulation ? | En C++, par session (décision 3) |
| Toute opération reconstruit-elle le modèle à chaud ? | Oui ; seul un changement de microcontrôleur ou de support provoque un reset (décision 6) |
| Comment noter un point de connexion d’une carte ? | `@<nom>`, les trous gardant leur notation (décision 7) |
| Quelle profondeur pour les modèles des nouveaux composants ? | Le modèle électrique est enrichi, dans les limites de la décision 8 |
| Que deviennent les composants quand le support change ? | Ceux qui ne tiennent plus sont listés, et retirés seulement sur demande (#129) |

Deux sujets sont **reportés** hors de cette épique : les cartes filles qui s’empilent sur une carte, et les autres
formats de carte (Uno, Nano, Pico), à ouvrir après #130.
