# Changelog

Les changements notables de SiliconForge, du plus récent au plus ancien. Le format suit
[Keep a Changelog](https://keepachangelog.com/) et [Common Changelog](https://common-changelog.org/).

Chaque version commence par un court résumé, puis range ses entrées sous `Breaking`, `Added`, `Changed`, `Fixed` et
`Security` (les catégories vides sont omises). Une entrée dit en une ligne ce qui change pour vous et se termine par ses
références. Le détail des mécanismes reste dans l’ADR, le guide ou la pull request cités.

## Unreleased

### Breaking
- Le serveur MCP de la fenêtre est celui de WebFront : adresse `http://127.0.0.1:<port>/mcp` sur un port à lui, révision `2025-11-25` seulement avec une session (`Mcp-Session-Id`), corps d’une requête limité à 60 000 octets. Une configuration écrite à la main qui visait `…/mcp/` est à adapter (#246).
- `SILICONFORGE_MCP_TOKEN` doit compter 32 à 1024 caractères ASCII visibles, sans espace : un jeton plus court, accepté jusqu’ici dès 16, est refusé au démarrage (#246).
- Le clavier matriciel a un seul état `key` (la touche tenue, réglable par son caractère) à la place de `key0`…`keyHash` : les scénarios et les appels d’agent qui les nommaient sont à adapter (#132).
- La photorésistance (30 ms, 300 ms vers le noir) et la thermistance (5 s) ont un temps de réponse par défaut ; `responseTime` à 0 rend la réponse immédiate d’avant (#132).

### Added
- La fenêtre s’ouvre sur un écran d’accueil quand rien n’est nommé au lancement : microcontrôleur ou FPGA, des exemples dessinés, ce qui a été ouvert récemment. Une case ou `--no-welcome` le supprime ; le menu Project le rouvre (#312).
- Un design FPGA fabrique ses horloges avec l’oscillateur interne et les PLL de sa puce (`OSC`, `OSCZ`, `rPLL`, `PLLVR`), à leurs rapports et phases exacts ; la section Design les nomme et dit pourquoi une PLL ne se verrouille pas. L’exemple « FPGA clocks » en montre deux (#344).
- Le VHDL se construit aussi sous Windows : un design démarré en VHDL passe par `ghdl synth`, les mêmes commandes partout, et un GHDL décompressé se désigne par `SILICONFORGE_GHDL`. Un projet déjà démarré garde ses commandes (#299).
- L’inspecteur d’un FPGA donne la somme des courants de ses broches par banque d’E/S ; il ne montrait aucune somme, les broches n’étant comptées que par port d’AVR (#304).
- Le VHDL est qualifié au-delà du clignotant : la netliste que GHDL fait d’un design à mémoire, table, entités à générique et automate rejoue à l’identique la trace de référence d’Icarus Verilog (#299).
- Un design se démarre depuis la fenêtre en Verilog ou en VHDL : en VHDL, son source est `rtl/blink.vhd` et ses commandes passent par GHDL. Le dialogue prévient quand GHDL manque sur le poste (#299).
- Un design écrit en VHDL s’exécute : l’exemple « FPGA blink in VHDL » charge la netliste que GHDL et Yosys font de `designs/blink-vhdl/blink.vhd`, jumeau du clignotant Verilog. Vérifié sous Linux (OSS CAD Suite, GHDL 7.0.0-dev), jusqu’au bitstream ; la distribution Windows n’a pas GHDL (#299).
- Dans Design signals, un déclenchement attend aussi une valeur : « = value » fige l’affichage à l’instant où un bus prend la valeur tapée, en hexadécimal, en binaire ou en décimal (#300).
- La carte se programme depuis la fenêtre : le manifeste nomme les commandes (`program`, `openFPGALoader -b tangnano4k build/blink.fs` pour un design démarré), le bouton Program les lance avec un accord à part de celui de la construction et montre ce qu’elles répondent. Non essayé sur une vraie carte (#301).
- Un projet FPGA pour une Tang Nano 4K ou 9K s’écrit comme un projet pour Gowin EDA, les outils du fabricant : « Export for Gowin EDA… », dans la section Build, écrit le fichier de projet (mêmes sources, mêmes broches) et l’horloge de la carte en contrainte de temps. Non ouvert dans Gowin EDA : comparé aux projets que Sipeed publie (#301).
- Une construction en cours s’arrête depuis la fenêtre : le bouton Build devient Stop tant que les commandes tournent, la commande en cours est terminée avec ce qu’elle avait lancé, et rien n’est chargé (#299).
- La carte New demande d’où part le projet (une plaque vide, ou un exemple choisi dans la galerie de son environnement) et propose de nouveau, d’un clic, ce qui a été ouvert récemment ; sur une plaque vide sans circuit de départ, la ligne d’aide est lisible (#312).
- L’appareil Design signals mesure et déclenche : deux curseurs, posés d’un clic sur le changement le plus proche, donnent un intervalle et sa fréquence ; un déclenchement fige l’affichage sur le front d’un signal, attendu par la capture de l’application et non par la fenêtre, avec ce que le design a fait avant et après (#347).
- Dans Design signals, un port du design dit son sens et la broche où les contraintes l’ont placé, et « Tick the ports » les suit tous : les broches se tracent avec les signaux internes, sur le même axe de temps (#347).
- Les vues du processeur viennent de son architecture et de la description de sa puce : registres, drapeaux, listing et pile d’appels par un fournisseur (`ui/architectures.js`, l’AVR d’abord), et le témoin de la LED de carte par `package.led` de la description. Un FPGA n’a plus ni drapeaux ni vue Debug dans sa section Design (#315).
- La fenêtre se compose d’après l’environnement de sa puce, et garde une disposition pour chacun : la vue de la plaque, les sections repliées, l’onglet de la colonne latérale et les appareils du banc d’un FPGA ne sont plus ceux d’un microcontrôleur. La galerie montre d’abord les exemples de l’environnement, et la netliste d’un design déposée sur la fenêtre avec ses contraintes est chargée (#313).
- L’appareil Design signals garde, pour chaque design, les signaux que vous avez choisis : le design qui revient (après un redémarrage, ou un passage par un microcontrôleur) les retrouve (#347).
- La section Build dit quels outils de la chaîne ouverte sont sur le poste avant qu’une construction ne soit tentée, et comment y remédier quand Yosys manque (#391).
- L’agent travaille sur un FPGA : `status` dit ce que la puce est et donne les étapes d’un design, `load_design` charge une netliste et ses contraintes, et `build` lance les commandes du manifeste que la personne a approuvées dans la fenêtre, sans pouvoir les approuver à sa place (#386).
- Démarrer un design depuis la fenêtre : dans un projet sans manifeste, la section Build propose de créer, pour une Tang Nano 4K ou 9K, le source d’un clignotant, ses contraintes et un manifeste qui se construit tel quel jusqu’au bitstream ; aucun fichier existant n’est remplacé (#384).
- Ce que le placement-routage dit d’un design : le manifeste nomme le rapport de nextpnr (`timing`), et la construction rend la fréquence que chaque horloge atteint contre celle demandée, et l’occupation de la puce après placement. `docs/PROJECT.md` donne les commandes de la chaîne ouverte jusqu’au bitstream pour les Tang Nano 4K et 9K (#381).
- L’éditeur colore Verilog, SystemVerilog et VHDL, numérote les lignes, et marque dans sa marge les lignes que la dernière construction a mises en cause ; **Next** va de l’une à l’autre (#380).
- Ce qu’un design prend de la puce : le manifeste nomme le rapport `stat -json` de Yosys (`usage`), et la construction le compare aux LUT, registres, mémoires en bloc et PLL que la puce contient (#346).
- La fenêtre a une section Build : elle montre les commandes du projet avant de les lancer, puis les erreurs et avertissements des outils (un clic ouvre le source à sa ligne) et la sortie de chaque commande (#346).
- Un projet se construit depuis l’application : `sf.build` lance les commandes de son manifeste une fois approuvées, relève les messages de Yosys, d’Icarus Verilog et de GHDL en diagnostics, et charge le design ou le firmware (#346).
- L’application trouve la chaîne de synthèse du poste (Yosys et les outils d’OSS CAD Suite) et dit ce qui manque (`sf.toolchain`) ; une suite non activée se désigne par `SILICONFORGE_OSS_CAD_SUITE` (#346).
- Manifeste de projet `siliconforge.json` : il dit ce que le projet vise (environnement, puce ou carte), ses sources, son sommet, ses commandes de construction et ce qui se charge ; il est vérifié contre le catalogue, donné à la page par `sf.project`, et la graine d’un dossier de travail en écrit un (#306, `docs/PROJECT.md`).
- Primitives Gowin : un design qui instancie les tampons d’E/S `IBUF`, `OBUF`, `TBUF` et `IOBUF` s’exécute sur une puce Gowin, par un registre de primitives par fabricant (#344).
- Moteur FPGA : un design pilote ou relâche une broche (tampon à trois états, port bidirectionnel) et relit ce que la broche montre ; une ligne à collecteur ouvert comme en I2C devient possible. La haute impédance reste limitée aux broches (#345).
- Appareil « Design signals » du banc, pour un FPGA : les signaux du design choisis par leur chemin sont tracés à mesure qu’ils changent, un bus avec sa valeur en hexadécimal, décimal ou binaire, et s’exportent en VCD (#347).
- Le pont sert les signaux internes d’un design FPGA : leur liste, le choix de ceux à suivre, leurs changements lus par curseur et leur export VCD (`sf.design.signals`, `.watch`, `.changes`, `.vcd`) (#347).
- Exemple « FPGA 7-segment counter » : une Tang Nano 4K compte de 0 à 9 sur un afficheur 7 segments câblé à son connecteur ; la touche S2 tient le chiffre (#343).
- Exemple « FPGA PWM » : la LED d’une Tang Nano 4K respire sous une impulsion de largeur variable ; la touche S2 tient la largeur (#343).
- La tension d’une broche montrée par la fenêtre, l’oscilloscope et l’agent est celle de sa banque d’E/S : 1,8 V, et non 3,3 V, pour une sortie haute de la banque 3 d’une Tang Nano (#304).
- Exemple « FPGA counter 9K » : les six LED d’une Tang Nano 9K comptent en binaire, ses deux touches remettent le compte à zéro et l’arrêtent (#343).
- Les exemples FPGA sont sur les cartes Tang Nano : « FPGA blink » et « FPGA serial hello » sur la 4K, « FPGA blink 9K » sur la 9K, dont la LED s’allume au niveau bas comme sur la carte (#343).
- Carte Tang Nano 9K : le GW1NR-9 sur la carte de Sipeed, avec ses deux connecteurs, son oscillateur, ses six LED (allumées par une broche basse) et ses deux touches ; un point interne d’une carte peut être une broche sans connecteur ou une alimentation (#343).
- Une carte donne leur tension aux banques d’E/S de sa puce (`banks`) : une broche pilote, est tirée et lit son niveau à la tension de sa banque, 1,8 V pour les touches de la Tang Nano 4K (#304).
- Carte Tang Nano 4K : le GW1NSR-4C sur la carte de Sipeed, posée à côté de la plaque, avec ses deux connecteurs, son oscillateur de 27 MHz, sa LED et ses deux touches ; le brochage vient du schéma de Sipeed. Le point d’une carte au potentiel de sa puce est le rail d’alimentation, et une carte peut porter `2V5` et `1V8` (#343).
- Exemple « FPGA blink 9K » : le clignotant sur un GW1NR-9, avec l’horloge et les broches d’une Tang Nano 9K (#298).
- Exemple « FPGA serial hello » : un GW1NSR-4C émet « Hello, FPGA! » à 115 200 bauds depuis une ROM de son design ; l’analyseur logique le décode (#298).
- Un scénario de banc nomme `design` (netliste et contraintes) à la place de `firmware` pour un FPGA : `siliconforge bench run scenarios/fpga-blink.json` vérifie le clignotant du GW1NSR-4C, et la fenêtre charge le design d’un scénario qu’elle vient d’exécuter (#306).
- Un FPGA est un environnement à côté du microcontrôleur : la carte « New » propose le GW1NSR-4C (Tang Nano 4K) et le GW1NR-9 (Tang Nano 9K), posés sur une carte d’adaptation de leur boîtier ; « Load design… » charge la netlist que Yosys a faite de votre Verilog et ses contraintes `.cst` ; l’exemple « FPGA blink » fait clignoter une LED du circuit ([guide FPGA](FPGA.md), #337).
- Moteur FPGA : la netlist JSON de Yosys est lue, aplatie et exécutée à deux états (opérateurs mot à mot, portes, registres, verrous, mémoires `$mem_v2`, hiérarchie), vérifiée contre Icarus Verilog sur des traces enregistrées ; ce qu’il ne sait pas exécuter est refusé avec le nom de la cellule ([guide FPGA](FPGA.md), ADR 0014, #324, #325, #326, #327).
- La vue « Pinout » suit le boîtier : un boîtier plat (QFN, QFP) est dessiné sur quatre côtés, à sa taille ; pour un FPGA, le panneau du processeur dit ce que contient le design (#314).
- Les signaux internes d’un design FPGA s’enregistrent et s’écrivent en VCD (`fpga::Trace`), et un banc mesure la vitesse du moteur (`siliconforge_fpga_bench`, `docs/benchmarks/fpga-engine.json`) (#327, #328).
- Un circuit peut donner une horloge à sa puce (`chip.oscillators`) : un FPGA la reçoit sans événement à chaque front (#337).
- Vue Debug dans la section CPU, à la place de la grille des 32 registres : le programme désassemblé autour du compteur ordinal (AVR), des points d’arrêt posés d’un clic sur une ligne, les registres d’E/S par leur nom (`PORTB`, `TCCR0A`…) avec un filtre, et une fenêtre sur la mémoire (données, programme, EEPROM). Les registres généraux restent sous un repli. La lecture ne change rien à l’émulation.
- Trois dispositions des panneaux : portable (instruments plus bas, colonne plus étroite, un appareil à la fois), habituelle, et grand écran (colonne à gauche de la plaque, appareils du banc côte à côte sous elle). La disposition grand écran est prise d’office dans une fenêtre de 1800 px et plus ; les trois se choisissent par View > Arrangement, et le choix est gardé.
- Les instruments et la colonne latérale (banc et moniteur série, terminal, sources) se détachent dans une fenêtre à eux : un bouton sur chaque panneau, ou les entrées « Instruments in Their Own Window » et « Side Column in Its Own Window » du menu View. La plaque prend la place libérée ; fermer la fenêtre de la vue ramène le panneau. Les vues détachées sont retrouvées au lancement suivant, à leur place. Fenêtres détachées et fenêtre principale partagent les voies de l’analyseur : anneaux sur les pattes, voie pointée, Alt-clic sur une patte. Dans un navigateur, la vue s’ouvre dans une fenêtre du navigateur.
- Le menu File de la fenêtre native ouvre un firmware (`Cmd/Ctrl+O`), un circuit ou une description de MCU par un dialogue de fichiers du système ; les mêmes commandes, dans un navigateur, ouvrent le sélecteur de la page.
- La fenêtre porte le nom du circuit, « Arduino demo — SiliconForge », précédé d’une puce tant qu’il a des modifications non enregistrées ; dans un navigateur, l’onglet fait de même.
- Sur une plaque nue, un lien « open an example… » sous les circuits de départ ouvre la palette sur tous les exemples (firmware et circuit) ; les cartes des circuits de départ sont opaques.
- La palette du catalogue trouve aussi les commandes des menus : une recherche qui commence par `>`, ou `Ctrl+Maj+P`, les liste sous leur chemin, et `Entrée` fait ce que fait l’entrée du menu ([charte de l’éditeur](CIRCUIT-EDITOR.md#les-commandes)).
- Dans la fenêtre native, un clic droit sur une pièce de la plaque ouvre un menu contextuel natif : dupliquer, tourner, copier, couper, supprimer, et la couleur d’un fil ([charte de l’éditeur](CIRCUIT-EDITOR.md)).
- Un appareil du banc que le circuit n’a pas (alimentation, générateur, charge, multimètre) propose de l’ajouter : son bouton arme la pièce comme depuis le catalogue, et le prochain clic sur la plaque la pose. Le renvoi à la documentation disparaît de ces panneaux.
- Un mode focus donne toute la zone de travail à la plaque : la touche `M`, le bouton à droite des onglets de la carte ou l’entrée « Focus on the Board » du menu View retirent les instruments et la colonne latérale, puis les rendent tels quels.
- La lecture des curseurs de l’analyseur s’écrit sur la trace, entre A et B (écart et fréquence) ou à côté de A seul ; la ligne de mode d’emploi sous la trace disparaît, ses gestes passent dans l’infobulle de la trace et un bouton « Clear cursors » paraît quand il y a un curseur ([instruments](INSTRUMENTS.md)).
- Les voies de l’analyseur et de l’oscilloscope ont une puce au-dessus de la trace, au numéro et à la couleur de l’anneau dessiné sur leur patte : un clic replie la voie, pointer une puce, une voie ou un anneau éclaire les deux côtés, et Alt-clic sur une patte de la puce l’ajoute aux voies ou l’en retire ([instruments](INSTRUMENTS.md)).
- Un fichier glissé au-dessus de la fenêtre est annoncé par un voile qui dit ce qu’un dépôt charge (firmware, circuit, description de MCU) ; Run, Step et Reset ont une icône, et la marque « running » bat tant que l’émulation tourne.
- Deux séparateurs dans la zone de travail : la hauteur des instruments et la largeur de la colonne latérale se règlent à la souris ou aux flèches, un double clic rend la taille par défaut, et les tailles sont gardées (`ui/layout.js`).
- La fenêtre native a une barre de menus (File, View, Simulation, Help) à la suite des menus Application et Edit du système : nouveau circuit, exemples, enregistrement, vues, thème, exécution et vitesse, raccourcis. Dans un navigateur, la page garde ses boutons (`ui/menu.js`).
- `--mcp-port` choisit le port du serveur MCP de la fenêtre (#245, #246).
- Captures de chaque histoire de l’éditeur dans les thèmes clair et sombre, refaites par `tools/editor-captures.sh` dans `docs/images/editor/` (#154, `docs/CIRCUIT-EDITOR.md`).
- Recette de l’éditeur de circuit : guide d’utilisation illustré, liste des raccourcis (`?`), audit d’accessibilité (#135, `docs/CIRCUIT-EDITOR.md`).
- Glisser une carte depuis la palette vers l’endroit où la poser (#190, `docs/CIRCUIT-EDITOR.md`).
- Voir les noms des broches du 74HC595 au zoom, le contact du relais basculer, les halos du ruban WS2812B, et régler la température du DS18B20 et du LM75 au-dessus du composant sélectionné (#133).
- Poser un encodeur rotatif, donner un rebond reproductible à tout contact mécanique, choisir les touches du clavier (`layout`), et essayer les exemples `encoder` et `keypad` (#132, `docs/CIRCUITS.md`).
- Manipuler sur la plaque : inverseur glissé, clavier flottant, curseurs au-dessus des capteurs sélectionnés ; les trois DIP forment une entrée du catalogue (#132).
- Poser des transistors NPN, PNP et un MOSFET canal N du catalogue, voir les états des diodes, condensateurs et transistors (région, puissance, surchauffe, claquage) sur le dessin et dans l’inspecteur (#131, `docs/CIRCUITS.md`).

### Fixed
- Un design Verilog qui instancie un module à paramètres s’exécute : le moteur refusait le module que Yosys en dérive (`$paramod\…`), pris pour une cellule inconnue. Trouvé en qualifiant le VHDL (#299).

- La compilation ne lance plus ensemble les fichiers qui incluent le pont de l’application : avec Ninja, les deux `main.cpp` (8 Go chacun avec GCC) ne sont jamais compilés en même temps, et les fichiers des tests du pont passent un par un. Ensemble, ils épuisaient la mémoire d’une machine de 16 Go, et la CI Linux était tuée ou dépassait sa limite de temps.
- Sous un thème à contraste élevé de Windows, la légende du brochage se lit aussi avec le thème clair ; un petit bouton garde 28 px de large dans une fenêtre étroite.
- Dans le catalogue, la molette fait défiler la colonne sous le pointeur (catégories, liste, aperçu) au lieu de déplacer la plaque dessous, et `Tab` garde la catégorie courante en vue. La molette est rendue de même à l’inspecteur et à la liste des problèmes quand ils défilent.
- Tout ce qui déborde montre son ascenseur, que macOS cachait : catalogue, inspecteur, colonne latérale, moniteur série, vue Debug, brochage, instruments, liste des circuits, exemples, raccourcis et sources.
- Lancée depuis le terminal d’un éditeur Snap (VS Code, VSCodium), la fenêtre répare l’environnement hérité que WebKit ne supporte pas : elle est construite avant le thread de la simulation, comme WebFront l’exige (#255).
- Une session du service reprise depuis le disque garde les modifications non enregistrées de son circuit : en choisir un autre les met en brouillon (#233).
- Une session du service refuse la modification qui porterait son circuit au-delà de 256 Kio, au lieu de le perdre à la reprise (#232).

### Changed
- Le moteur FPGA ne relit à un front que les registres dont une entrée a changé, quand les horloges sont des entrées du design : deux à huit fois plus vite quand des registres sont au repos, sans effet sur un simple compteur (#297).
- Les fichiers de l’interface sont des modules ES : chacun exporte ce qu’il offre et importe ce dont il dépend, et les globales `window.SiliconForge*` de la page disparaissent. `window.siliconForge` (automatisation) et `window.SiliconForge` (dessins de composants et de cartes) restent (#310).
- xterm et Prism ne sont chargés qu’à la première session du Terminal et au premier fichier des Sources : la fenêtre charge 20 scripts et 354 ko de moins à l’ouverture. Le démarrage est mesuré par `UI-Startup` (`docs/benchmarks/ui-startup.json`) (#310).
- Le menu Project liste les puces par environnement, avec le boîtier et les broches de chacune, à la place d’un sélecteur natif d’identifiants ; le dock et la pastille de sélection suivent la largeur de la plaque, les registres celle de la section CPU, et non plus celle de la fenêtre (#311).
- La page passe deux fois moins de temps sur chaque trame d’état (0,34 à 0,56 ms au lieu de 0,95 à 1,20 ms) : une vue de la plaque n’est dessinée que lorsqu’elle est montrée, et la liste des broches comme les registres du CPU n’écrivent que ce qui a changé (#309).
- Construire depuis les sources demande moitié moins de mémoire : la plus grosse compilation passe de 8,8 à 4,4 Go avec GCC, le pont étant compilé une seule fois et chaque type d’application WebFront dans sa propre unité (#393).
- La tension d’alimentation vient de la puce au lieu d’être fixée à 5 V : le rail du circuit, les sorties, les tirages et les seuils d’un FPGA sont à 3,3 V ; la trame d’état et la description de la puce disent `supplyVoltage`. Rien ne change pour les trois AVR, à 5 V (#304).
- La trame d’état dit `processor` et `environment` ; pour une puce sans processeur, `pc` est `null` et ce qui demande un processeur (firmware, pas à pas, points d’arrêt) est refusé avec `siliconforge.noProcessor` (#305).
- En mode focus, les instruments et la colonne latérale reviennent chacun par-dessus la plaque, en tiroir, depuis un bouton de l’en-tête de la carte ; `Échap` ou le même bouton les retire.
- Dans la fenêtre native, « Export… » ouvre le dialogue d’enregistrement du système, qui propose le nom du circuit, au lieu d’un téléchargement ; dans un navigateur, le téléchargement reste.
- La palette des commandes (`>`, `Ctrl+Maj+P`) trouve aussi les circuits du projet et les brouillons, sous « File › Open Circuit ».
- Le moniteur série prend sa propre fenêtre, sans le reste de l’onglet Bench : bouton dans son en-tête, entrée du menu **View**.
- Les exemples s’ouvrent depuis une galerie : une carte par exemple, avec son circuit dessiné sur sa plaque d’essai, son nom et ce qu’il montre, et une recherche. Elle remplace la liste « Open an example… » du menu **Project** et s’ouvre aussi depuis la plaque nue.
- La vue Debug gagne « Step over » (un appel court jusqu’à son retour), la pile d’appels lue sur la pile de la puce (une estimation : les adresses de retour qui suivent un appel) et les points d’arrêt sur accès mémoire : l’émulation s’arrête quand un registre, donné par son nom, ou une adresse est écrit ou lu.
- En disposition grand écran, l’inspecteur a sa colonne à droite de la plaque, qui garde sa taille quelle que soit la sélection. Sous 1200 px de large, la fenêtre prend d’elle-même la disposition portable (menu **View › Arrangement** pour en choisir une autre).
- Chaque onglet de la colonne latérale (Bench, Terminal, Sources) prend sa propre fenêtre : bouton de la colonne pour l’onglet affiché, menu **View** pour chacun et pour la colonne entière. La colonne garde ses autres onglets ; les sources restent dans la fenêtre tant qu’un fichier a des modifications non enregistrées, et ce que leur fenêtre n’a pas enregistré revient avec elle quand elle se ferme.
- Sélectionner une pièce sur la plaque marque, dans l’analyseur et l’oscilloscope, les voies des pattes câblées à cette pièce, aussi quand les instruments sont dans leur propre fenêtre ; les curseurs A et B suivent le panneau d’une fenêtre à l’autre.
- Pointer une voie de l’analyseur ou de l’oscilloscope éclaire, avec l’anneau de sa patte, tout le réseau de cette patte sur la plaque.
- La fenêtre native retrouve sa place et sa taille au lancement, et l’application garde elle-même les préférences de la page (thème, tailles des panneaux, vue et onglet choisis, sections repliées, appareils affichés, récents du dock) dans le dossier d’état de l’utilisateur (`siliconforge.preferences.json`) : le stockage d’une page suivait le port de son adresse et se perdait d’un lancement à l’autre. Dans un navigateur et pour le service, rien ne change : le stockage du navigateur.
- Le nom du circuit, dans la barre, ouvre la liste des circuits (embarqués, du projet, brouillons) ; `F2`, un double clic ou l’entrée « Rename… » le renomment. Le sélecteur de circuit quitte le menu **Project** : le nom n’est plus écrit qu’une fois.
- Le texte de l’interface tient en cinq tailles (11, 12, 13, 15 et 20 px, jetons `--text-xs` à `--text-xl`) au lieu d’une quinzaine ; les dessins (plaque, brochage) gardent leurs unités, et l’afficheur d’un appareil du banc reste l’image d’un afficheur.
- SiliconForge passe à WebFront 1.7.0 : il apporte le titre de fenêtre, les fenêtres ouvertes par la page, les dialogues de fichiers, les préférences et les fenêtres satellites, que l’interface utilise (`docs/WEBFRONT-1.7.md`).
- Dans sa fenêtre, `siliconforge` n’affiche plus l’adresse `http://…` au démarrage : elle s’affiche avec `--browser`, `--no-browser`, `--port`, `WEBFRONT_PORT` ou `--address`, quand l’interface est faite pour être ouverte ailleurs. L’aide présente le navigateur comme une option.
- Les sections de l’onglet Bench (Agent, Bench, Serial monitor, CPU) se replient sur leur en-tête ; une section sans rien à montrer se replie d’elle-même et dit pourquoi, le CPU est replié au départ avec PC et SREG dans son en-tête, et le moniteur série prend la hauteur rendue.
- Le dock et le zoom de l’éditeur ont une bande à eux sous la plaque, qu’ils ne recouvrent plus ; l’aide contextuelle se lit dans la barre d’état (`docs/CIRCUIT-EDITOR.md`).
- Une seule barre en haut de la fenêtre : le circuit, le firmware et le microcontrôleur se choisissent dans le menu **Project**, le nom du circuit est à côté, et le nombre de cycles et la cadence réelle passent dans une barre d’état sous la zone de travail.
- L’ambre ne marque plus que l’action principale : un onglet choisi est une surface relevée, un état actif (Live, appareil affiché) est bleu, un avertissement a sa couleur ; un bouton désactivé se voit (`docs/CIRCUIT-EDITOR.md`).
- La description du circuit s’ouvre par le bouton d’information à côté des onglets Breadboard, Pinout et Pins, au lieu d’une ligne qui passait sous les outils ; ces onglets sont calés à gauche.
- L’inspecteur et les bulles de l’éditeur sont presque opaques ; un panneau Bench sans scénario ni exécution ne montre plus ses deux listes vides.
- SiliconForge passe à WebFront 1.5.1, dont le MCP de l’application doit remplacer le serveur MCP de SiliconForge (#240, #244, `docs/WEBFRONT-1.5.md`).
- La racine du service (`siliconforge --saas`) redirige par `303` vers une nouvelle session, et SiliconForge passe à WebFront 1.4.0 : après la mise à jour, rechargez les pages restées ouvertes (#231, `docs/WEBFRONT-1.4.md`).
- Le ruban WS2812B suit sa fiche (zéro de 0,20 à 0,41 µs, un de 0,64 à 1,00 µs, verrou à 80 µs, 36 mA par LED au blanc) et le SG90 parcourt 60° en 0,12 s (#133).
- Le DS18B20 compte dans `errors` les créneaux plus rapides que sa fiche, ne laisse écrire que la résolution dans sa configuration et reprend TH, TL et celle-ci à la mise sous tension (#133, `docs/CIRCUITS.md`).
- Un circuit de 200 composants s’ouvre, se glisse et s’annule dans ses budgets (#135, `docs/CIRCUIT-EDITOR.md`).
- Le diagnostic d’entrée flottante ne porte plus que sur les broches que le firmware lit (#190, `docs/CIRCUIT-EDITOR.md`).
- La palette tient ses budgets avec 500 types et un zoom coûte moins de travail par image ; la période d’image n’est pas tenue partout (#190, `docs/CIRCUIT-EDITOR.md`).
- Les sorties du 74HC595 ont la résistance et les limites de leur fiche technique et ne sont plus écrêtées à 35 mA : un diagnostic signale le dépassement (#133, `docs/CIRCUITS.md`).
- La bobine du relais est une inductance commandée par un transistor, avec sa diode de roue libre : les contacts changent quelques millisecondes après la commande (#133).
- Les capacités des composants d’un fil de bus s’ajoutent ; le thermostat écrit la température à quatre décimales (`T=25.0000`) (#133).
- La LED RGB se règle par `common` (`cathode`, `anode`) et un seuil par couleur ; les anciens circuits sont lus comme tels et se simulent comme avant (#131).
- Le buzzer passif mesure sa fréquence sur une fenêtre glissante ; les exemples `pwm_dac` (ondulation visible) et `transistor_switch` (charge de 200 mA incluse) changent de montage (#131).
- Les sorties de l’ATmega2560 (26 Ω à l’état haut, 23 Ω à l’état bas) et de l’ATtiny424 (27 Ω et 23 Ω) prennent les résistances lues sur leurs fiches techniques (#137, `docs/CIRCUITS.md`).
- Les contrôles de la fenêtre font au moins 28 px à la souris et 44 px au doigt, et les textes dessinés sur la plaque et la carte Mega sont plus contrastés (#200, `docs/CIRCUIT-EDITOR.md`).
- Sous un thème à contraste élevé de Windows, les états montrés par une couleur gardent une marque (#200).
- La page ne défile plus de côté dans une fenêtre de 320 px (#200).
- La plaque reste visible dans une fenêtre de 1 000 px ou moins, et donc au zoom à 200 %, où elle disparaissait (#200).

### Fixed
- Terminal : sur les systèmes où le bac à sable de Claude Code ne peut pas démarrer (Ubuntu 24.04 et suivants), la première commande n’échoue plus ; la fenêtre le désactive, le dit, et Claude Code demande avant les commandes (#229, `docs/TERMINAL.md`).
- Le moniteur série ne garde plus de caractères d’avant une réinitialisation, et ne perd plus les premiers d’un firmware que l’on charge (#135).
- L’aide contextuelle de l’éditeur tient sur une ligne dans une fenêtre de 1 024 px sous macOS, au lieu d’en prendre une à la plaque (#135).
- La pastille et le dock ne recouvrent plus la sélection ni la barre d’outils (#135).
- Un fil branché sur un point de la carte Mega se sélectionne sans erreur, et sa longueur n’est plus comparée à la limite d’un fil de plaque (#135).
- La plaque n’est plus réduite par une bande vide sous l’analyseur logique : les instruments ont la hauteur de l’analyseur et la plaque prend le reste (#116).
- La vue Breadboard garde une hauteur stable (au moins 45 % de la zone et 320 px), quel que soit le circuit ; les cartes de départ flottent au-dessus de la plaque nue, la carte Save ne recouvre plus les onglets, la barre du haut tient sur une ligne à 1110 px, les instruments et la colonne latérale restent dans la fenêtre.
- La vue de la carte Mega tient la cadence de 60 images par seconde : les noms des trous ne restent plus dans le dessin, cachés, quand la vue s’éloigne (5 ms par image de moins) ; `tests/ui/measure-frame-period.sh` refuse de démarrer quand l’économiseur d’écran est actif, s’exécute sous un inhibiteur d’inactivité et rapporte ses mesures (#190).
- Les icônes des diagnostics et la vignette de l’inspecteur s’affichent à leur taille ; la carte New propose les supports du microcontrôleur choisi (#135).
- Les chargeurs de fichiers s’atteignent au clavier et les contrastes insuffisants de l’éditeur sont corrigés (#135).
- Après une copie refusée par le presse-papiers du système, le collage pose cette copie et non un fragment plus ancien ; un collage qui ne pose rien après une copie le dit (#153).
- Les éditions de l’agent se voient comme les vôtres : pose, fil tendu, vue amenée sur la zone modifiée, résumé et **Undo** aussi pour ce qui ne crée rien ; un glisser en cours n’est plus redessiné sous le pointeur (#134, `docs/AGENT-MCP.md`).
- En mode `--saas`, la page racine `/` part pour une nouvelle session avant de se connecter, et n’en réserve plus qu’une (#152).

## [0.1.0] - 2026-12-05

Première version de SiliconForge, un banc d’essai simulé pour microcontrôleurs sur lequel un agent de programmation peut
compiler, essayer et corriger un firmware : émulateur AVR au cycle près, plaque d’essai et éditeur de circuit,
instruments, scénarios de banc, pilotage par MCP et service en ligne. SiliconForge reste un démonstrateur, à compiler
depuis les sources. Les recettes de l’éditeur de circuit ne sont pas toutes remplies (#116).

### Added
- Émuler l’ATmega328P au cycle près, qualifié avec exceptions documentées, et charger un firmware Intel HEX ou ELF, avec pause, pas à pas et vitesse réglable (#48, `docs/QUALIFICATION.md`).
- Émuler aussi l’ATtiny424 et l’ATmega2560, avec une partie de leurs périphériques, et décrire une puce AVR en JSON, importable depuis un ATDF (#29, #31, #111, `docs/MCU-DESCRIPTIONS.md`).
- Utiliser l’application native sous Linux, macOS et Windows : carte, brochage, moniteur série, registres et exemples précompilés (#1, #30, `README.md`).
- Décrire un montage en JSON sur la plaque d’essai, avec un modèle électrique non linéaire et transitoire : diodes, transistors, condensateurs, inductances et courants des broches (#44, #143, #165, #176, `docs/CIRCUITS.md`).
- Composer un circuit à la souris ou au clavier : palette et dock, câblage, inspecteur, sélection multiple, annulation, zoom et enregistrement (#125, #127, #142, #144, #147, #150, `docs/CIRCUIT-EDITOR.md`).
- Choisir le support, plaque d’essai de plusieurs formats ou carte tout-en-un, dont une carte au format Arduino Mega 2560 (#129, #130, #182, #183, `docs/CIRCUIT-EDITOR.md`).
- Suivre en direct les erreurs de montage (court-circuit, surcharge, surchauffe) et appliquer la correction proposée (#128, #181, `docs/CIRCUIT-EDITOR.md`).
- Monter des composants passifs, semi-conducteurs, interrupteurs, clavier, capteurs, registre à décalage, servo, relais et LED WS2812B (#131, #132, #133, #168, `docs/CIRCUITS.md`).
- Simuler les écrans TFT ILI9341 et ILI9481 et l’afficheur LCD 1602, en parallèle ou en I2C, avec comparaison à une image de référence (#88, #97, `docs/CIRCUITS.md`).
- Mesurer avec l’analyseur logique, l’oscilloscope, le multimètre, l’alimentation, la charge et le générateur de signaux, et exporter en VCD (#46, #82, #83, `docs/INSTRUMENTS.md`).
- Rejouer des scénarios versionnés avec `siliconforge bench`, qui rend un verdict, un rapport et une trace reproductibles (#66, #68, #81, `docs/BANC.md`).
- Lancer Claude Code, Codex, OpenCode ou Mistral Vibe dans le terminal de la fenêtre, et éditer les sources avec leurs différences Git (#69, #71, `docs/TERMINAL.md`, `docs/EDITOR.md`).
- Laisser un agent piloter l’émulation et modifier le circuit par MCP, sous les yeux de la personne (#78, #159, #187, `docs/AGENT-MCP.md`).
- Servir un démonstrateur en ligne avec `--saas` : une session par URL, persistante, déployable derrière un proxy HTTPS (#107, #108, #109, #110, `docs/SAAS.md`).

### Security
- Le serveur MCP local est authentifié par jeton, et chaque client du terminal demande l’accord avant d’agir hors du projet (#78, #170, #175, `docs/TERMINAL.md`).
- En mode `--saas`, le terminal et MCP sont absents, les fichiers sont confinés au répertoire de la session et les ressources sont bornées (#107, `docs/SAAS.md`).

[Unreleased]: https://github.com/ambroise-leclerc/SiliconForge/compare/v0.1.0...HEAD
[0.1.0]: https://github.com/ambroise-leclerc/SiliconForge/releases/tag/v0.1.0
