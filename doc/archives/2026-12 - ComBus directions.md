# Archive — ComBus directions (branche `combus-directions-rework`)

Document **figé** : il n'est plus tenu à jour. Il garde ce qu'une session neuve doit savoir du chantier sans relire ses conversations. Le concept et la doc sont dans la doc du projet, en anglais ([Channel Directions](../../src/core/system/combus/channel_directions.md), [syntaxe `.cb`](../configuration/cb_syntax.md), [README du builder](../../scripts/combus_builder/README.md)) ; l'historique détaillé est dans git (`git log main..combus-directions-rework`).

Archivé le 2026-12-06. État : tout est commité et poussé, la validation complète est verte ; mergé dans `main` le 2026-12-06 (`--no-ff`), branche supprimée. Point de test : le tag annoté `test/combus-directions-2026-12-06`.

---

## 1. Ce que le chantier a livré

Un seul mot, `direction`, disait deux choses : ce qui passe entre deux nœuds, et qui produit entre les cartes d'un nœud. Il est remplacé par deux champs, un par portée.

- **`boardDirection`**, sur un `SYSTEM` seulement, vu de la carte qui le déclare. La diffusion entre cartes ne change pas.
- **`nodeDirection`**, dans le `.cb` d'un **coupler** seulement, vu de la prise : `uplink` (la machine calcule et envoie à la fiche), `downlink` (reçu de la fiche), `both_or`. C'est le seul endroit où une direction entre nœuds s'écrit : le coupler dit ce qui voyage, le `BASE` du type n'écrit rien.
- **Le `BASE` du type est diffusé de la carte mère vers les extensions**, sans rien écrire ; un `both_or` de coupler reste partagé par OU entre toutes les cartes. `boardDirection` est refusé sur un `BASE`.
- **Les extensions prennent les couplers de la carte mère** (trouvé par le monkey, décidé par le propriétaire) : la carte mère diffuse le `BASE`, donc aussi les canaux qu'un coupler apporte. Chaque extension a les mêmes canaux et les mêmes MD5 ; seule la carte mère a le lien, les canaux locaux et la chaîne du coupler.
- **La carte mère** (`IS_MAINBOARD`) porte la télécommande et les couplers : `HAS_REMOTE`, `HAS_REMOTE_*` et `HAS_COUPLER_*` sur une autre carte sont refusés, un nœud a exactement une carte mère, un env seul est la carte mère de son nœud.
- **`direction`, `downlink_pt` et `both_pt` sont refusés** (message qui donne le remplaçant). Tous les `.cb` sont convertis.
- **Le lien télécommande ne porte que les entrées du type** : plus de commande relayée pour une remorque, plus de miroir du `BASE` du type sur la télécommande.
- **Un lien entre nœuds sans table est refusé au démarrage** (`combus_link_check()`), comme tout lien refusé du link rework : il aurait fait sa poignée de main, passé `ALIVE` et n'aurait livré aucun canal.
- **`betweenNodes` retiré du bus généré**, avec les trois lecteurs du chemin sans table entre nœuds (`combus_frame.cpp`, `combus_rx.cpp`, `combus_link_supervisor.cpp`). `ChanFlow` ne porte plus que `betweenBoards` ; un canal numérique passe de 16 à 12 octets.
- **`RemoteSourceDev::release()` retiré**, et la remise à la valeur sûre du module de la télécommande à la perte du lien : le gestionnaire des sources est le seul propriétaire de la règle « aucune source ne pilote, entrées à leur valeur sûre ».

## 2. Décisions du propriétaire

- Le coupler est la seule norme d'un lien entre nœuds : la direction y est écrite une fois, vue de la prise ; la fiche en reçoit la vue miroir. Pourquoi pas de direction entre nœuds sur le `BASE` du type : tous les liens réels ont une table (la direction y serait écrite deux fois et pourrait se contredire) ; elle dépend du rôle de chaque bout, pas du canal ; le `BASE` doit devenir une convention de canaux machine ; un futur lien « `BASE` tel quel » sera un coupler.
- Aucune commande de la télécommande ne passe par un coupler : tout passe par le module d'entrée de la télécommande.
- Pas de période de compatibilité (projet privé).

## 3. Validation (2026-12-06)

| Contrôle | Résultat |
|---|---|
| pytest du builder | 1445 (83 tests de règles dans `test_directions.py`, 241 du monkey sur ses 120 graines par défaut) |
| Mutants du builder | 22 sur 22 tués par les tests de règles, plus 4 sur l'héritage des couplers par les extensions ; 20 sur 22 par le monkey seul (les deux autres, `direction` et `downlink_pt` acceptés, sont refusés quand même avec un autre message) |
| Monkey de la génération (`test_monkey_generation.py` : canaux synthétiques, vrais types sur 1 à 4 cartes, liens et télécommande aléatoires) | 3000 graines (1000 à 3999) puis 6000 (10000 à 15999), vert ; il a trouvé un trou de R3 (`nodeDirection: none` passait sur le `BASE` d'un type), corrigé, et le coupler sur la carte mère d'un nœud à plusieurs cartes (réglé : les extensions héritent des couplers) |
| Compilations (`.pio/build_all.sh`, 10 envs) | 10/10 |
| Suites Unity (`test_combus_loopback`, `test_peer_link`, `test_remote_link`, `test_one_type`, `test_runlevel`, `test_remote_source`) | 6/6 |
| Banc à deux cartes (`bench.py --a COM4 --b COM6 A B C`) | 53/53 |
| En-têtes de la Volvo | identiques à l'ancien code, une fois `betweenNodes` masqué ; seuls changent `betweenNodes` et les MD5 |

Mutants sur le C++ : une trame qui écrit tous les canaux, et l'absence de reprise à la perte d'un lien entre cartes, font échouer `test_combus_loopback`. Le mutant « le gestionnaire ne rend plus les entrées » fait échouer `test_source_row3` et `test_not_driving_r1`.

À savoir : le banc reflashe la carte d'écho (COM6) ; après un passage du banc, remettre `bench_echo` avant de relancer les suites Unity. Les MD5 changent : reflasher la télécommande et la machine ensemble.

## 4. Laissé de côté, et où c'est repris

| Sujet | Où |
|---|---|
| Restes du chemin sans table entre nœuds : taille de trame de la vue `BASE` (`combus_tx.cpp`), comptage `INTER_NODE` de `wireCounts()`, attente du MD5 `BASE` dans `combus_link_start()`, génération de `combus_base_md5.h` | [WIP - ComBus processors](<../WIP - ComBus processors.md>) §4 |
| Un `boardDirection: downlink` sur un `BASE` (un producteur autre que la carte mère, désigné par `requires`, refusé aujourd'hui sur un `BASE`) | [WIP - Master](<../WIP - Master.md>) §4, au premier cas réel |
| Relier deux cartes mères par un coupler (double commande) | [WIP - Master](<../WIP - Master.md>) §4 |
| Retrait de `layerOk()` : le second préalable est réglé ; reste le contrôle du builder « une table de lien qui n'est pas une source ne vise jamais un `BOARD` » | [WIP - ComBus processors](<../WIP - ComBus processors.md>) §4 |
| **Limite acceptée** (propriétaire, 2026-12-06) : un canal `SYSTEM` mort (reçu, produit par personne) ou `none` déclaré sur une partie des cartes : MD5 `SYSTEM` différents. Existait avant le chantier ; le build avertit | [WIP - Master](<../WIP - Master.md>) §1 bis |
| `GEAR_BUS` et `SUBGEAR_BUS` sont des états calculés déclarés `BASE` | [WIP - ComBus processors](<../WIP - ComBus processors.md>) §2.6 |

## 5. Reprendre après ce chantier

- Lire d'abord [WIP - Master](<../WIP - Master.md>) : le chantier suivant est la norme des channels communs (§2, ordre 1), qui s'écrira directement dans le format `nodeDirection` et `boardDirection`.
- Les règles de travail : `CLAUDE.md`, puis [ia-guidelines.md](../ia-guidelines.md).
- Les outils de validation sont dans `.pio/` (ignoré par git, propre à ce poste) : `build_all.sh`, `unity_all.sh`, `unity_one.sh`, le banc ci-dessus.
