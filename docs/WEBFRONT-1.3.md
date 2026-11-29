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

Trois contournements que SiliconForge avait signalés à WebFront disparaissent.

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

`checkEqual`/`requireEqual` (WebFront#669) affichent les deux opérandes d'une comparaison qui échoue. Ils sont
disponibles, mais les quelque 1 150 `check(a == b)` existants ne sont pas convertis : on les utilisera dans le code
nouveau et quand on retouchera un test.

## Pour le mode SaaS (épique #90)

Les évolutions de WebFront demandées par l'ADR 0012 sont toutes livrées dans la 1.3.0 :

| Besoin | WebFront | Story |
| --- | --- | --- |
| Espaces d'application sous `/s/<id>/` (`app.spaces`, `WebFront::Space`, fermeture de la dernière page) | #671 | #93 |
| WebSocket ouvert dans le répertoire de la page, déploiement sous un sous-chemin | #672 | #93 |
| Segment secret masqué dans les journaux (`app.addSecretPrefix("/s/")`) | #673 | #93 |
| `Referrer-Policy: no-referrer`, `nosniff`, `Cache-Control` des pages HTML | #674 | #93 |
| Interface embarquée depuis CMake (`webfront_embed_directory`) | #675 | #95 |

Elles ne sont pas encore utilisées : les stories #92 à #95 les adopteront. Le paragraphe de l'ADR 0012 qui décrit
« ce que WebFront 1.2.0 fournit » devra être mis à jour quand l'ADR sera intégré.

## Évalué et non retenu

| Sujet | Décision | Raison |
| --- | --- | --- |
| Inspecteurs et `app.watch` (WebFront#680–#685) | Reporté | Ils font partie de l'environnement de développement de WebFront (`DeveloperApp`), que SiliconForge n'utilise pas. L'état de l'émulation est déjà exposé par notre serveur MCP. |
| En-têtes `<webfront/testing/bdd/Core.hpp>` plus légers (WebFront#669) | Reporté | Seul `main()` passe à `bdd/Runner.hpp`. Les fichiers de test gardent `Bdd.hpp` ; le gain se mesurera avec `TestBuildTime.yml` avant de convertir les 28 fichiers. |

## Validation

Commandes : `cmake ..` puis `cmake --build .` dans `build/` (Release, `-DSILICONFORGE_WARNINGS_AS_ERRORS=ON`), puis
`ctest -j8`, sous GCC 16 et Linux (WebKitGTK).

- Compilation : passe.
- `ctest` : 274 tests sur 274 passent, suites d'interface comprises (`UI-TerminalClients` : 77 s).
- Tests unitaires : 175 scénarios, 199 133 assertions.
- Couverture des opcodes : avec `SILICONFORGE_OPCODE_COVERAGE`, le fichier `.opcodes` est écrit.
- Après `UI-TerminalClients`, `~/.local/bin/claude` pointe toujours vers `~/.local/share/claude`.
- Windows (WebView2), macOS (WKWebView) : non vérifiés localement, à confirmer par la CI.
