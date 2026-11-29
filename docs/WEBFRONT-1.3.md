# Passage à WebFront 1.3

SiliconForge épingle le tag [`v1.3.0`](https://github.com/ambroise-leclerc/WebFront/releases/tag/v1.3.0) de WebFront
(commit `0fab9f82a4f7d3592e0df6686baf60c0975b4c34`, publié le 28 novembre 2026). `CPM_WebFront_SOURCE` permet toujours
une surcharge locale. Ce document succède au [bilan 1.2](WEBFRONT-1.2.md), qui devient historique.

## Ce qui change pour nous depuis la 1.2.0

| Changement de WebFront | Effet sur SiliconForge |
| --- | --- |
| Ctrl+C n'interrompt plus une commande dans le terminal de l'environnement de développement (WebFront#721) | Sans effet : le terminal de SiliconForge repose sur `PtyPage`, inchangé entre les deux versions. |
| `providesViewProof()` exigé des frontends personnalisés (WebFront#680) | Sans effet : l'application n'utilise que les frontends de WebFront. |
| Noms `webfront.inspector.*` réservés pour `cppFunction` (WebFront#680) | Sans effet : nos fonctions sont toutes sous `sf.*`. |
| Écritures du projet par un outil externe refusées quand la vue est prouvée (WebFront#680) | Sans effet : nous n'utilisons pas `webfront.developer.*` ni `webfront.commands.*`. |
| `WebFront.js` ouvre son WebSocket dans le répertoire de la page (WebFront#671, #672) | Sans effet aujourd'hui : l'interface est servie à la racine. C'est ce qu'il faut pour `/s/<id>/` (#93). |
| `+` littéral et caractères de contrôle refusés dans le chemin d'un fichier (WebFront#672) | Sans effet : aucun fichier de `ui/` n'a de `+` dans son nom. |

La compilation avec `-Werror` passe sans modification du code existant.

## Adopté dans cette version

Trois contournements que SiliconForge avait signalés à WebFront disparaissent, et les comparaisons affichent leurs
opérandes quand elles échouent.

- **Profil XDG des clients du terminal (WebFront#664).** Les tests d'interface donnent au navigateur un profil XDG
  jetable sous `build/`. Un client lancé dans le terminal en héritait, s'installait dedans et redirigeait
  `~/.local/bin/claude` vers l'arbre de compilation. Jusqu'ici, `UI-TerminalClients` transmettait les vraies valeurs
  par `SILICONFORGE_CLIENT_ENV_XDG_*_HOME`. Désormais, les aides de test de WebFront les exportent elles-mêmes
  (`WEBFRONT_TEST_REAL_XDG_DATA_HOME`, `WEBFRONT_TEST_REAL_XDG_CACHE_HOME`, marquées par `WEBFRONT_TEST_XDG_CAPTURED`).
  `terminal::clientEnvironment` les rend au client, ou retire la variable si elle était absente. Le mécanisme générique
  `SILICONFORGE_CLIENT_ENV_<NOM>` est supprimé. La correction couvre maintenant tous les tests d'interface, plus seulement
  `UI-TerminalClients`.
- **`approx` de `webfront::bdd` (WebFront#669).** `tests/support/Approx.hpp` est supprimé. Les 102 comparaisons de
  tensions, courants et fréquences utilisent `approx(v)`, avec la même sémantique (epsilon relatif d'environ 1,19e-5,
  `.epsilon()`, `.margin()`). En cas d'échec, l'écart est maintenant affiché.
- **Fin de run des tests (WebFront#669).** La couverture des opcodes (ADR 0006) était enregistrée par le destructeur d'un
  objet de `main()`, donc après le résumé. Elle est maintenant enregistrée par le `runEnding` d'un `webfront::bdd::Listener`,
  avant le résumé et le rapport JUnit. `main()` n'inclut plus que `bdd/Runner.hpp`. `OpcodeCoverageSession` reste en
  place pour les outils de qualification (`Differential`, `Programs`), qui n'utilisent pas le framework.

- **`checkEqual` et `requireEqual` (WebFront#669).** Un `check(a == b)` qui échoue ne disait que la ligne ; ces deux
  fonctions affichent les deux opérandes (nombres, chaînes, énumérations, et conteneurs de ces types), et `{?}` pour un
  type qu'elles ne savent pas écrire. 1 115 assertions sont converties par un script. Il ne touche qu'à un `==` seul au
  premier niveau, sans opérateur de priorité plus basse autour (`&`, `|`, `?:`, `&&`, `,`), et laisse les comparaisons
  avec `approx`, qui expliquent déjà leur échec. Deux entiers sont comparés par leur valeur, quel que soit leur signe :
  `checkEqual(u, -1)` est faux pour un non signé, là où `u == -1` le convertissait. Tous les tests passent avec cette
  règle plus stricte. Le code nouveau écrit `checkEqual(a, b)` ; `check(condition)` reste pour le reste.

  Sous MSVC, `nlohmann::json` se convertit implicitement en `std::string_view` : `checkEqual` de WebFront 1.3.0 comparait
  alors deux valeurs JSON comme des chaînes et levait `type_error.302` (WebFront#739). `tests/support/JsonChecks.hpp`
  ajoute des surcharges plus contraintes qui comparent un opérande JSON avec `==` et l'écrivent en JSON. Les fichiers de
  test qui comparent du JSON l'incluent ; elles disparaîtront quand WebFront#739 sera corrigé.

## Pour le mode SaaS (épique #90)

Les évolutions de WebFront demandées par l'ADR 0012 sont toutes livrées dans la 1.3.0 :

| Besoin | WebFront | Story |
| --- | --- | --- |
| Espaces d'application sous `/s/<id>/` (`app.spaces`, `WebFront::Space`, fermeture de la dernière page) | #671 | #93 |
| WebSocket ouvert dans le répertoire de la page, déploiement sous un sous-chemin | #672 | #93 |
| Segment secret masqué dans les journaux (`app.addSecretPrefix("/s/")`) | #673 | #93 |
| `Referrer-Policy: no-referrer`, `nosniff`, `Cache-Control` des pages HTML | #674 | #93 |
| Interface embarquée depuis CMake (`webfront_embed_directory`) | #675 | #95 |

Elles ne sont pas encore utilisées : les stories #92 à #95 les adopteront. L'[ADR 0012](adr/0012-double-nature-et-mode-saas.md)
décrit ce que WebFront fournit depuis la 1.3.0, avec ces noms d'API.

## Évalué et non retenu

| Sujet | Décision | Raison |
| --- | --- | --- |
| Inspecteurs et `app.watch` (WebFront#680–#685) | Reporté | Ils font partie de l'environnement de développement de WebFront (`DeveloperApp`), que SiliconForge n'utilise pas. L'état de l'émulation est déjà exposé par notre serveur MCP. |
| En-têtes `<webfront/testing/bdd/Core.hpp>` plus légers (WebFront#669) | Non retenu | Mesuré : aucun gain (voir ci-dessous). Seul `main()` passe à `bdd/Runner.hpp`. |

### En-têtes légers de `webfront::bdd` : mesure

`bdd/Core.hpp` évite `<chrono>`, `<thread>` et `<fstream>`, que `Bdd.hpp` apporte. La branche
`measure/bdd-light-headers` remplace `Bdd.hpp` par `bdd/Core.hpp` dans les 28 fichiers de test, plus `bdd/Approx.hpp`
ou `bdd/Matchers.hpp` dans ceux qui s'en servent. Elle compile et passe les tests. `TestBuildTime.yml` l'a comparée à
`feature/webfront-1.3` sur le même exécuteur
([exécution 46246707493](https://github.com/ambroise-leclerc/SiliconForge/actions/runs/46246707493)) :

| Plateforme | Sources des tests (CPU) | Compilation complète (CPU) | Temps réel |
| --- | ---: | ---: | ---: |
| Linux, GCC 16 | 581,6 s → 580,3 s (−0 %) | 1410 s → 1409 s (−0 %) | 297 s → 299 s (+0 %) |
| macOS, AppleClang (sans l'application) | 144,9 s → 150,1 s (+4 %) | 310 s → 297 s (−4 %) | 66 s → 64 s (−4 %) |
| Windows, MSVC | 585,3 s → 580,1 s (−1 %) | 1293 s → 1321 s (+2 %) | 281 s → 293 s (+4 %) |

En local (GCC 16, 24 cœurs, Ninja), les sources des tests passent de 490 s à 485 s de CPU (−1 %). Les écarts restent
dans le bruit de mesure. Les tests incluent `siliconforge/core/Mcu.hpp`, qui apporte déjà `<chrono>`, et des en-têtes
bien plus lourds que le framework (nlohmann::json, le modèle des microcontrôleurs) : ce que `bdd/Core.hpp` évite est
déjà payé. Les fichiers gardent donc `Bdd.hpp`, plus simple à écrire.

## Validation

Commandes : `cmake ..` puis `cmake --build .` dans `build/` (Release, `-DSILICONFORGE_WARNINGS_AS_ERRORS=ON`), puis
`ctest -j8`, sous GCC 16 et Linux (WebKitGTK).

- Compilation : passe.
- `ctest` : 274 tests sur 274 passent, suites d'interface comprises (`UI-TerminalClients` : 77 s).
- Tests unitaires : 175 scénarios, 199 133 assertions, avant comme après la conversion vers `checkEqual`.
- Couverture des opcodes : avec `SILICONFORGE_OPCODE_COVERAGE`, le fichier `.opcodes` est écrit.
- Après `UI-TerminalClients`, `~/.local/bin/claude` pointe toujours vers `~/.local/share/claude`.
- Windows (WebView2), macOS (WKWebView) : non vérifiés localement, à confirmer par la CI.
