# Passage à WebFront 1.4

SiliconForge épingle le tag [`v1.4.0`](https://github.com/ambroise-leclerc/WebFront/releases/tag/v1.4.0) de WebFront
(commit `b1a5aed9e456434822e89f34dfc764f8d149a57f`, publié le 8 décembre 2026). Ce document succède au
[bilan 1.3](WEBFRONT-1.3.md), qui devient historique.

## Ce qui change pour nous depuis la 1.3.0

| Changement de WebFront | Effet sur SiliconForge |
| --- | --- |
| Messages d'appel et de retour avec un en-tête de 12 octets | Une page et un serveur de versions différentes ne se parlent plus : une page restée ouverte se recharge après la mise à jour. |
| `Content-Security-Policy` sur le HTML embarqué dans l'exécutable | Aucun : l'interface ne charge rien d'une autre origine. Les tests d'interface, qui servent l'interface embarquée, passent avec elle. |
| Pas de pont pour une page en cadre (`<iframe>`) | Aucun : l'interface n'est pas mise en cadre. `framedBridgePaths` reste vide. |
| Connexions HTTP/1.1 persistantes | Aucun changement de code. |
| Types non transportables par le pont refusés à la compilation | La compilation passe sans modification. |

## Adopté dans cette version

- **Racine du service (WebFront#740, #741).** `GET /` répond `303` vers une nouvelle session
  (`app.addRootRoute`, `http::redirectReply`). La page racine qui partait vers `/new/` en JavaScript
  (`/lobby/gate.js`, #152) disparaît.
- **`checkEqual` sur du JSON (WebFront#739).** `tests/support/JsonChecks.hpp` est supprimé.

## Non adopté

Les flux (`webfront::Stream`), la reconnexion (`webFront.reconnect`), les restrictions d'appelant
(`webfront::callers`) et `@webfront/store` ne répondent à aucun besoin ouvert de SiliconForge.
