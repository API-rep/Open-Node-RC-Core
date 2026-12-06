# ComBus directions

Statut : **règles à valider** (document `WIP`), ouvert le 2026-12-06 sur la branche `combus-directions-rework`. Aucun code n'est écrit. Premier chantier du [WIP Master](<WIP - Master.md>) §4 (« Le `BASE` du type diffusé dans le nœud »), pris avant la norme des channels communs : elle s'écrira directement dans le bon format.
Public : le propriétaire et les sessions de travail sur le ComBus Builder.
Plan : §1 objectif, §2 vocabulaire, §3 règles, §4 résultat attendu, §5 ce que la règle casse, §6 étapes et preuves, §7 questions ouvertes.

## 1. Objectif

Séparer deux choses qu'un seul mot, `direction`, mélange aujourd'hui :

- **entre les nœuds** : ce qu'un coupler fait passer d'une machine à une autre ;
- **entre les cartes d'un nœud** : qui produit un channel et qui le reçoit.

Depuis le modèle B, le `BASE` du type est le profil de la machine : il ne sort plus du nœud. La télécommande a sa propre table (les entrées), les liens entre machines passent par les couplers. Or les `BASE` du dumper sont encore `downlink_pt`, « reçu d'un autre nœud, puis relayé » : la première moitié ne décrit plus rien.

## 2. Vocabulaire

| Mot | Où | Sens |
|---|---|---|
| `nodeDirection` | champ du `.cb`, **dans un coupler seulement** | ce que le coupler fait passer, vu de la prise (socket) ; la fiche (plug) en reçoit la vue miroir |
| `boardDirection` | champ du `.cb`, **sur un `SYSTEM` seulement** | entre les cartes du nœud, vu de la carte qui déclare |
| `betweenNodes`, `betweenBoards` | champs du code généré (`ChanFlow`) | remplis par le builder ; `betweenBoards` est lu par chaque lien entre cartes, `betweenNodes` n'est plus lu (§6, étape D5) |
| carte mère | `IS_MAINBOARD` | la carte qui parle au monde : télécommande, couplers, commandes, runlevel |

## 3. Règles

Chaque règle : une phrase, un exemple, la preuve prévue.

**R1. `nodeDirection` n'est écrit que dans le `.cb` d'un coupler, vu de la prise.** Valeurs : `uplink`, `downlink`, `both`, `none`, `uplink_or`, `downlink_or`, `both_or`. `downlink_pt` disparaît : dans un coupler, il devient `uplink` (la machine calcule la valeur et l'envoie à la prise).
Exemple : `TEST_BRAKE_BUS` du `test_coupler` passe de `downlink_pt` à `nodeDirection: uplink` ; la fiche en reçoit `downlink`.
Preuve : pytest, un coupler avec `downlink_pt` est refusé avec un message qui donne `uplink` ; le flux des liens est inchangé pour les channels convertis.

**R2. Tout le `BASE` est diffusé de la carte mère vers les extensions ; `boardDirection` est refusé sur un `BASE`, sauf un channel `both_or` d'un coupler.** Ce channel reste partagé par OU entre toutes les cartes du nœud, dans les deux sens (`TEST_COUPLED_FAIL`). Pour tout autre `BASE`, `betweenBoards` est `Uplink` sur la carte mère et `Downlink` sur les autres.
Exemple : sur une remorque à deux cartes, `TEST_TILT_ANGLE` (reçu de la prise par la carte mère) arrive sur l'extension.
Preuve : pytest sur les tableaux générés (§4) ; banc à deux cartes.
Vers la remorque, seuls partent les channels du coupler (table du lien) : le reste du `BASE` ne quitte jamais le nœud.

**R3. `nodeDirection` est refusé sur un `BASE` du type.** La vue de la fiche est dérivée du coupler.
Pourquoi : tous les liens réels entre nœuds ont une table, la direction y serait écrite deux fois et pourrait se contredire (le code de `links.py:474-479`) ; elle dépend du rôle de chaque bout, pas du canal (entre deux nœuds du même type, « le meneur envoie, le suiveur reçoit » demande un côté par bout, ce que fait un coupler) ; le `BASE` doit devenir une convention de channels machine, et une direction décrit une relation entre deux nœuds, donc un lien ; un futur lien « `BASE` tel quel » (double traction, télémétrie) sera un coupler, avec sa table construite à partir du `BASE` du type.
Exemple : `BRAKE_BUS` du dumper n'a plus de direction ; `nodeDirection: downlink` dessus : build refusé.
Preuve : pytest.

**R4. Un `SYSTEM` n'écrit que `boardDirection`, vu de la carte qui le déclare ; un `BOARD` n'écrit aucune direction.** Les règles de la diffusion ne changent pas (un seul `uplink`, `both` jamais mélangé avec un sens simple, contenu identique sur toutes les cartes).
Exemple : `RUNLEVEL` : `boardDirection: uplink` ; les 25 `direction: none` de `ps4.cb` disparaissent.
Preuve : les tests de diffusion existants, réécrits au nouveau mot ; un `SYSTEM` déclaré sur deux cartes avec deux `uplink` reste refusé.

**R5. `HAS_REMOTE`, `HAS_REMOTE_*` et `HAS_COUPLER_*` exigent `IS_MAINBOARD`, sur une machine.** La notion calculée de « carte reliée » (`INTER_NODE_FLAGS`, `is_connected_board()`, `check_single_connected_board()`) laisse place à ce contrôle. Un nœud à plusieurs cartes a exactement une carte mère. Les télécommandes (`IS_REMOTE`) ne sont pas concernées.
Exemple : une extension avec `HAS_REMOTE` : build refusé ; deux cartes `IS_MAINBOARD` dans un nœud : refusé.
Preuve : pytest ; compilation de tous les envs (§6, D0).

**R6. `direction` est refusé partout.** Pas de période de compatibilité (projet privé). Le message donne le remplaçant. Tous les `.cb` sont convertis.
Preuve : une recherche dans `src/`, `doc/`, `scripts/` et les YAML des tests ne trouve plus `direction:`, `downlink_pt`, `both_pt` ; le résultat est collé au rapport.

**R7. Un `SYSTEM` déclaré sur plusieurs cartes est cohérent.** Déjà fait par `diffusion.py` (conflit de sens, contenu comparé : type, thème, valeur, `zeroAt`) ; les contrôles passent sur `boardDirection`.
Preuve : les tests de diffusion existants, au nouveau mot.

**R8. Le lien télécommande ne porte que les entrées du type.** Plus de commande relayée pour une remorque : tout passe par le module d'entrée de la télécommande. `_relayed()`, la part « commandes des couplers » de `remote_commands()` et le contrôle « deux sources, la télécommande et la prise » (`links.py:372, 406-411, 414-433`) sont retirés.
Preuve : pytest `test_remote_contract.py` réécrit ; le lien de la télécommande ne contient que des entrées.

**R9. Le miroir `BASE` du type est retiré de la télécommande** (`remote_channels()`). Son firmware ne lit aucun channel du `BASE` ; le futur retour de santé vers la télécommande sera une table explicite. Les deux MD5 (machine et télécommande) changent : reflasher les deux ensemble.

**R10. Un lien entre nœuds sans table est refusé au démarrage.** Avec R3, le builder génère `betweenNodes = None` partout. Un tel lien, encore accepté (`combus_link_setup.cpp:294` ne refuse qu'une table entre cartes), ferait sa poignée de main, passerait `ALIVE`, laisserait `NODE_LINK_FAIL` sain et n'écrirait aucun channel : un lien qui a l'air sain et ne livre rien. Il suit la règle du lien refusé du link rework (revue 08, constat 4) : refus dans le log, puis perte levée.
Exemple : un `ComDev` `INTER_NODE` sans `peer` : refus au démarrage, `NODE_LINK_FAIL` levé.
Preuve : test Unity qui échoue d'abord sur l'ancien code (le lien passe `ALIVE`).

## 4. Résultat attendu (`betweenBoards`)

| Déclaré | Carte mère | Autre carte |
|---|---|---|
| `BASE` (du type, ou d'un coupler sauf `both_or`) | `Uplink` | `Downlink` |
| `BASE` `both_or` d'un coupler | `Both`, fusion OU | idem |
| `SYSTEM`, déclaré `uplink` sur une carte | `Uplink` sur la déclarante, miroir ailleurs (diffusion inchangée) | |
| `SYSTEM` `both`, `both_or`, `none`, `*_or` | comme aujourd'hui | |
| `BOARD` | `None` | `None` |
| env `IS_REMOTE` | aucune diffusion interne | |

`betweenNodes` : `None` partout (D5 retire le champ). Cas qui doivent être essayés (§3.7 de `ia-guidelines.md`) : nœud à une carte, à deux cartes, à trois ; carte mère seule ; extension qui déclare `HAS_REMOTE` ; deux cartes mères ; aucune carte mère ; coupler sans `both_or`, avec `both_or` ; `SYSTEM` produit par une extension ; `downlink_pt`, `direction`, `both_pt` en entrée ; `nodeDirection` sur un `BASE` du type, sur un `SYSTEM`, sur un `BOARD` ; `boardDirection` sur un `BASE`, sur un `BOARD`.

## 5. Ce que les règles cassent dans le travail mergé le 2026-12-05

- **`RemoteSourceDev::release()`** (`remote_source.h/.cpp`, `remote_node_source.h/.cpp`, `bench_main.cpp`) : il rend, à chaque cycle où une source ne pilote pas, ce qu'elle écrit au-delà des entrées. Après R8, la télécommande ne relaie plus rien. **Décision demandée (§7, Q1).**
- **`test/test_peer_link/test_peer_link.cpp`** : la section « THE REMOTE THAT DOES NOT DRIVE » (R1, R2, R4) et `test_source_row1` à `row3` vérifient `TEST_LIGHTS` et `TEST_BRAKE_BUS` relayés par `kRemoteLink` : réécrits ou retirés selon Q1.
- **`test_combus_loopback`** (lignes ~2345-2398) et **`test_remote_link`** (ligne 37) vérifient les directions générées : réécrits. Le chemin sans table entre nœuds disparaît (R10) : leurs tests passent sur un lien entre cartes, ou sur un lien avec table.
- **Docs** : `src/core/system/input/README.md` (`release()`, « the commands relayed by a coupler », section du module de la télécommande), `scripts/combus_builder/README.md` §6 et §7, `doc/configuration/cb_syntax.md`, `src/core/system/combus/channel_directions.md`, `doc/linking_nodes.md`, [WIP Remote firmware](<WIP - Remote firmware.md>) §2, §3 (« les commandes relayées (`downlink_pt`) »), §4, et [WIP ComBus processors](<WIP - ComBus processors.md>) §4 (préalable de `layerOk()`, à mettre à jour à D5).
- **`.cb` à convertir** (12 avec `downlink_pt`, plus les `direction` simples) : dumper `combus/*.cb` (6), `light/light.cb`, `processors/*.cb`, `test_coupler`, `test_tractor`, `test_trailer`, `test_lights`, `core/system/**` (`runlevel.cb`, `failsafe_*.cb`, `vbat_fail.cb`, `*_link_fail.cb`, `inputs_safe_init.cb`), `ps4.cb`.
- **Envs sans `IS_MAINBOARD`** (R5) : `test_peer_link`, `test_runlevel`, `test_remote_source`, `bench_tractor`, `bench_trailer`, `bench_machine`, `bench_node_mainboard`. Ce flag active du code de la Volvo dans les envs de test qui la compilent (`test_runlevel` par exemple).

## 6. Étapes et preuves

Méthode : [ia-guidelines.md](ia-guidelines.md) §3.7. Un commit par intention, sur feu vert seulement.

| Étape | Contenu | Preuve |
|---|---|---|
| D0 | `IS_MAINBOARD` sur les 7 envs | les 10 compilations (`.pio/build_all.sh`) |
| D1 | Builder : champs `nodeDirection` / `boardDirection`, refus de `direction` et de `downlink_pt`, R2 à R5, R7 | pytest : chaque règle un test, qui échoue d'abord sur l'ancien code |
| D2 | `links.py` : R1, R3, R8, R9 | pytest (`test_couplers`, `test_remote_contract`, `test_remote_view`) |
| D3 | Conversion de tous les `.cb` (R6) | recherche collée au rapport ; en-têtes générés de la Volvo : seuls changent `betweenNodes` et les MD5, ligne par ligne |
| D4 | Firmware : R10, tests Unity adaptés, décision Q1 | 6 suites Unity, banc à deux cartes |
| D5 | **Fin de chantier** : retirer le chemin sans table entre nœuds et le champ `betweenNodes` du bus généré | test qui échoue d'abord, mutants, validation complète |
| D6 | Docs, mise à jour des WIP | relecture |

D5 retire les lecteurs `combus_frame.cpp:413-420` (l'indicateur `interNode`), `combus_rx.cpp:147` et `combus_link_supervisor.cpp:97`. `betweenBoards` reste : c'est lui que lit chaque lien entre cartes, rempli depuis `boardDirection` (`SYSTEM`) et par R2 (`BASE`). Ce retrait règle le second préalable au retrait de `layerOk()` ; `layerOk()` elle-même reste hors de ce chantier.

Validation complète à D4, D5 : 10 compilations, 6 suites Unity (`test_combus_loopback`, `test_peer_link`, `test_remote_link`, `test_one_type`, `test_runlevel`, `test_remote_source`), banc à deux cartes, pytest du builder, mutants sur R2, R5 et R10.

## 7. Décisions du propriétaire (2026-12-06)

- **`release()` retiré** (sans usage, ce serait une donnée morte de plus) : D4 retire `RemoteSourceDev::release()` et réécrit ou retire les tests de `test_peer_link` qui vérifient les commandes relayées.
- **Le commentaire du hook** (`combus_scons_hook.py:567`) disait `IS_MAINBOARD` et `IS_EXT_BOARD` « DEPRECATED » ; corrigé en D1 : `IS_MAINBOARD` est un critère du builder (R5), `IS_EXT_BOARD` ne l'est pas.
- **Un env mono-carte est la carte mère de son nœud**, flag ou non (`test_one_type`, `test_combus_loopback` n'ont pas besoin du flag).
- **MD5 de la vue `BASE`** : il hache `direction` ; après R3 le `BASE` du type n'en a plus. Changement attendu, mesuré avant et après (D3).
