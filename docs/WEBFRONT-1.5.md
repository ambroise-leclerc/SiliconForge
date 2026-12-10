# Passage à WebFront 1.5

SiliconForge épingle le tag [`v1.5.0`](https://github.com/BareNative/WebFront/releases/tag/v1.5.0) de WebFront
(commit `26922f4a635fef565acfae7c11cf63d425de9a32`, publié le 10 décembre 2026). Le dépôt de WebFront est désormais
`BareNative/WebFront`. Ce document succède au [bilan 1.4](WEBFRONT-1.4.md), qui devient historique.

## Ce qui change pour nous depuis la 1.4.0

La 1.5.0 n'annonce aucune rupture. La compilation passe sans modification.

| Changement de WebFront | Effet sur SiliconForge |
| --- | --- |
| MCP de l'application (`webfront::mcp::serve`, `mcp::expose`, ADR-030) | Pas encore adopté, voir ci-dessous. |
| Vues MCP Apps (`webfront_mcp_view`) | Aucun besoin ouvert. |
| Démarrage plus rapide sous Windows et pour une fenêtre WebKitGTK en distribution | Aucun changement de code. |

## Non adopté

Le MCP de l'application doit remplacer le serveur MCP de SiliconForge (`apps/siliconforge/Mcp.hpp`,
[#240](https://github.com/ambroise-leclerc/SiliconForge/issues/240)). En 1.5.0, il lui manque ce dont des clients
dépendent aujourd'hui :

- les arguments et les résultats sont des structures décrites : ni dictionnaire (`nets` de `circuit_get`, `at` d'un
  composant), ni valeur au type variable (`value` de `set_component`), ni objet libre (`operations` de `circuit_edit`) ;
- le jeton est tiré à chaque lancement : `SILICONFORGE_MCP_TOKEN` ne pourrait plus le fixer ;
- rien ne signale l'`initialize` d'un client : le message « le client n'a pas rejoint la fenêtre » en dépend ;
- seule la révision 2025-11-25 du protocole est servie.

Les flux (`webfront::Stream`), la reconnexion (`webFront.reconnect`), les restrictions d'appelant
(`webfront::callers`) et `@webfront/store` ne répondent toujours à aucun besoin ouvert de SiliconForge.
