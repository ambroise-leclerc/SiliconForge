# Passage à WebFront 1.7

SiliconForge épingle le tag [`v1.7.0`](https://github.com/BareNative/WebFront/releases/tag/v1.7.0) de WebFront
(commit `2c277b99124fae93f6c849b3d1ad6c471fbd8bb2`, publié le 24 décembre 2026). Ce document succède au
[bilan 1.5](WEBFRONT-1.5.md), qui devient historique.

## Le chemin depuis la 1.5.1

La 1.6.0 n'a pas été épinglée : rien de ce qu'elle apporte ne répondait à un besoin ouvert. En attendant la 1.7.0,
SiliconForge a suivi un commit de la branche `develop` de WebFront (`afca3498`, #272), qui avait déjà les services de
fenêtre dont l'interface avait besoin. Le tag ne s'en écarte que par la préparation de la version : numéros de version,
environnement de développement 1.5.1, mise en forme. Le côté page des services, recopié dans
`ui/vendor/webfront-services/services.mjs`, est identique dans les deux.

## Ce qui change pour nous depuis la 1.5.1

Ni la 1.6.0 ni la 1.7.0 n'annoncent de rupture. La compilation passe sans modification.

| Changement de WebFront | Effet sur SiliconForge |
| --- | --- |
| Titre de fenêtre modifiable (`setTitle()` du service de fenêtre, WebFront #1177) | Adopté : la fenêtre porte le nom du circuit et la marque de ses modifications (#273). |
| Dialogues de fichiers du système (`WindowControl::showFileDialog()`, WebFront #1188) | Adopté : ouvrir un firmware, un circuit ou une description (#271), « Export… » (#281). |
| Préférences gardées par l'application (`webfront::services::Preferences`, WebFront #1189) | Adopté : thème, tailles des panneaux, vue, sections, appareils, récents du dock (#277). |
| Fenêtres ouvertes et fermées par la page (`openWindow()`, `closeWindow()`, WebFront #1180) | Adopté : instruments et colonne latérale détachables (#278). |
| Fermeture d'une fenêtre secondaire signalée (`onWindowClosed()`, WebFront #1181) | Adopté : une vue dont on ferme la fenêtre revient dans la fenêtre principale (#278). |
| Fenêtres satellites (`satellite` de `openWindow()`, WebFront #1191) | Adopté : les vues détachées restent au-dessus de la fenêtre principale (#278). |
| La page d'une fenêtre secondaire agit sur sa propre fenêtre (WebFront #1178) | Les vues détachées ont été écrites avec ce comportement ; rien à changer. |
| Écrans et zones utilisables (`screens()`, WebFront #1182) | Non adopté, voir ci-dessous. |
| Vue directe sans socket (`WebFrontConfig::directView`, WebFront #1104) | Non adopté, voir ci-dessous. |
| Processus web perdu (`ViewOptions::webProcessLost`, WebFront #994) | Non adopté, voir ci-dessous. |
| Rendu natif, vue CEF sans fenêtre, scripts d'un agent par le MCP (1.6.0) | Aucun besoin ouvert. |
| Frontends Android et iOS | Aucun besoin ouvert ; WebFront ne les donne pas encore pour un niveau supporté. |

## Les services de fenêtre

Les services ne sont branchés que dans la fenêtre native, qui est le cas nominal. Dans un navigateur, l'interface
garde ses propres moyens : le stockage de la page pour les préférences, un onglet ou une fenêtre du navigateur pour une
vue détachée, un téléchargement pour « Export… ».

Trois points tiennent à la façon dont SiliconForge s'en sert :

- le dossier d'état porte le nom `siliconforge` ; la place de la fenêtre et les préférences y sont gardées, sauf sous
  les specs, qui reçoivent un dossier temporaire retiré à la fin ;
- les specs ne peuvent pas ouvrir de seconde fenêtre (le pilote de test de WebFront sert une seule page) : les vues
  détachées y sont vérifiées avec un substitut de l'ouverture de fenêtre ;
- un dialogue de fichiers ne s'ouvre pas sous les specs : `SILICONFORGE_TEST_CHOSEN_FILE` et
  `SILICONFORGE_TEST_SAVED_FILE` y donnent le fichier choisi.

## Non adopté

- **Écrans** (`screens()`) : la disposition grand écran (#279) se règle sur la largeur de la fenêtre, et une vue
  détachée retrouve sa place par `rememberAs`. Placer une vue sur un écran choisi n'a pas été demandé.
- **Vue directe** : SiliconForge sert aussi son interface à un navigateur (`--browser`, `--address`) et son MCP sur un
  port ; une fenêtre sans socket n'apporterait rien tant que ces usages restent, et Windows n'en a pas.
- **Processus web perdu** : aucun cas rapporté ; à reprendre si une fenêtre restée blanche se présente.

Les flux (`webfront::Stream`), la reconnexion (`webFront.reconnect`), les restrictions d'appelant
(`webfront::callers`) et `@webfront/store` ne répondent toujours à aucun besoin ouvert de SiliconForge.
