# Passage à WebFront 1.5

SiliconForge épingle le tag [`v1.5.1`](https://github.com/BareNative/WebFront/releases/tag/v1.5.1) de WebFront
(commit `21b638d4f2636095210185e2d182293dd41ca8be`, publié le 11 décembre 2026). Le dépôt de WebFront est désormais
`BareNative/WebFront`. Ce document succède au [bilan 1.4](WEBFRONT-1.4.md), qui devient historique.

## Ce qui change pour nous depuis la 1.4.0

Ni la 1.5.0 ni la 1.5.1 n'annoncent de rupture. La compilation passe sans modification.

| Changement de WebFront | Effet sur SiliconForge |
| --- | --- |
| MCP de l'application (`webfront::mcp::serve`, `mcp::expose`, ADR-030) | En cours d'adoption (#240), voir ci-dessous. |
| 1.5.1 : outils à schémas propres (`mcp::JsonSchema`), `Options::onSession` et `sessionHeaders`, `Options::token` | Ce qui manquait à la 1.5.0 pour remplacer le serveur de SiliconForge. |
| Vues MCP Apps (`webfront_mcp_view`) | Aucun besoin ouvert. |
| Démarrage plus rapide sous Windows et pour une fenêtre WebKitGTK en distribution | Aucun changement de code. |

## Le MCP de l'application

Le MCP de l'application remplace le serveur MCP de SiliconForge (`apps/siliconforge/Mcp.hpp`,
[#240](https://github.com/ambroise-leclerc/SiliconForge/issues/240)). La 1.5.0 n'avait pas de quoi le faire ; la 1.5.1
l'apporte :

| Besoin des clients de SiliconForge | Depuis la 1.5.1 |
| --- | --- |
| Dictionnaires (`nets`, `at`), valeur au type variable (`value` de `set_component`), objets libres (`operations` de `circuit_edit`) | `mcp::JsonSchema` et `mcp::JsonResult` ([WebFront #890](https://github.com/BareNative/WebFront/issues/890)) |
| Jeton fixé par `SILICONFORGE_MCP_TOKEN` | `Options::token` ([WebFront #892](https://github.com/BareNative/WebFront/issues/892)) |
| Savoir qu'un client a rejoint la fenêtre | `Options::onSession` et `Options::sessionHeaders` ([WebFront #891](https://github.com/BareNative/WebFront/issues/891)) |

Trois écarts restent. Ils sont acceptés, SiliconForge n'ayant pas encore d'utilisateurs :

- `SILICONFORGE_MCP_TOKEN` passe de 16 à 32 caractères minimum (la règle de `Options::token`) ;
- seule la révision 2025-11-25 du protocole est servie (2025-06-18, 2025-03-26 et 2024-11-05 aujourd'hui) ;
- le MCP écoute sur son propre port, et non plus sur `/mcp/` du serveur de la page.

Les recettes en ont montré d'autres, qui viennent de WebFront et n'ont pas de réglage :

- une requête est limitée à 60 000 octets (1 Mio aujourd'hui) : seule l'onde de `set_waveform` s'en approche, et ses
  4096 échantillons y tiennent s'ils sont écrits avec une douzaine de caractères chacun ;
- le refus d'un outil qui modifie, quand la personne garde la main, dit « The application does not allow writes now »
  (le journal de la fenêtre garde son texte) ;
- les outils n'ont plus de titre, et `bench_run`, qui charge quand il le peut, n'est plus annoncé en lecture seule.

La migration suit trois étapes : déclarer les outils à côté de l'ancien serveur
([#245](https://github.com/ambroise-leclerc/SiliconForge/issues/245)), faire passer les clients sur le nouveau et retirer
`Mcp.hpp` ([#246](https://github.com/ambroise-leclerc/SiliconForge/issues/246)), puis la recette des clients réels et la
documentation ([#247](https://github.com/ambroise-leclerc/SiliconForge/issues/247)). Tant que #246 n'est pas faite, les
clients parlent à l'ancien serveur et rien ne change pour eux.

## Non adopté

Les flux (`webfront::Stream`), la reconnexion (`webFront.reconnect`), les restrictions d'appelant
(`webfront::callers`) et `@webfront/store` ne répondent toujours à aucun besoin ouvert de SiliconForge.
