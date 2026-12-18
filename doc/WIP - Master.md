# WIP - Master

Point d'entrée des chantiers en cours et à venir : **le premier fichier à lire en reprenant le travail**, avant le sous-WIP du chantier visé. Créé le 2026-11-11, à la clôture du ComBus link rework.
Public : le propriétaire et les sessions de travail (humaines ou IA).

Pour reprendre une session : lire ce fichier, puis `CLAUDE.md` et [doc/ia-guidelines.md](ia-guidelines.md) (règles de travail), puis le sous-WIP du chantier en cours. Vocabulaire : [glossaire](glossary.md).

Convention : un sous-WIP (`doc/WIP - <sujet>.md`) est en français tant que son chantier est ouvert ; à la clôture, son contenu utile passe dans la doc du projet, en anglais, et le WIP est supprimé (l'historique reste dans git). Un chantier clos laisse une **archive figée** dans [doc/archives/](archives/) : ce qui a été livré, décidé, laissé de côté et où le reprendre, pour qu'une session neuve reparte sans l'historique de ses conversations.

---

## 1. Chantier en cours

**Chantier en cours : la norme des processors** (ouvert le 2026-12-08, branche `processors-rework`, [WIP ComBus processors](<WIP - ComBus processors.md>) §5 : formats `.cbcfg`, `.cbproc`, `.cbchain`, règles des chaînes, routage de couches, modules). Le chantier Common channels est clos et archivé : [archive du chantier](<archives/2026-12 - Common channels.md>) (catalogue de modèles `BASE` dans `src/core/config/combus/channels/`, choisis par les `.mtype` et les couplers). Mergé dans `main` le 2026-12-07, tag `test/common-channels-2026-12-07`. Le chantier suivant est la norme des processors (§2, ordre 2).

**Le chantier ComBus directions est clos et archivé** : [archive du chantier](<archives/2026-12 - ComBus directions.md>) (`nodeDirection` dans les couplers, `boardDirection` sur les `SYSTEM`, le `BASE` diffusé de la carte mère vers les extensions). Branche `combus-directions-rework`, validation complète verte le 2026-12-06 ; reste le merge dans `main` (feu vert du propriétaire). Le chantier suivant, la norme des channels communs (§2, ordre 1), s'écrira directement dans ce format.

**Le ComBus link rework est clos et archivé** : [archive du chantier](<archives/2026-12 - ComBus link rework.md>) (livré, revues 08 et 09 closes, limites acceptées, ce qui est repris ailleurs). Mergé dans `main` le 2026-12-05 (`26f5940`, poussé) : le chantier suivant part de `main`. Reste :

- **Doc** : relecture et mise à jour par la session doc, en parallèle du chantier suivant (la liste de ce qui a changé et de ce qui est à revoir lui a été donnée le 2026-12-05).

## 1 bis. Tableau d'avancement des reworks

Pour reprendre les tests à un moment donné : `git switch --detach <tag de test>` (ou `git switch <branche>` tant que le rework n'est pas mergé), puis la procédure sous le tableau. À mettre à jour à chaque étape validée et à chaque merge.

**Règle** : une branche de rework n'existe que tant qu'elle n'est pas mergée ; merge fait, la branche est supprimée et le point de test est un **tag annoté** `test/<rework>-<date>` (`git tag -l "test/*"` les liste). Un défaut trouvé aux tests se corrige par un petit commit sur `main`, et un nouveau tag marque le retest.

- **Statut** : à faire / en cours / effectué.
- **Debug** : `non` (rien d'essayé), `interne` (essais de Claude : pytest, mutants, monkey, suites Unity, banc à deux cartes), `externe` (revue indépendante, essais du propriétaire sur la machine).

| Rework | Statut | Debug | Branche ou tag de test | Merge | Preuves et reste à faire |
|---|---|---|---|---|---|
| ComBus link rework | effectué | interne + externe | branche supprimée (2026-12-06) | mergé dans `main` (`26f5940`, 2026-12-05) | interne : pytest 1146, 6 suites Unity, banc 53/53. Externe : revues Kimi 02 à 09, essais Volvo aux derniers flashs, tests externes effectués (propriétaire, 2026-12-06). Reste : un essai long à la prochaine démo RC, la Volvo à deux cartes (banc moteurs), le monkey long sur cartes (facultatif) |
| ComBus directions | effectué | interne | tag `test/combus-directions-2026-12-06` (branche supprimée après merge) | mergé dans `main` (2026-12-06, `--no-ff`) | interne : pytest 1445, 26 mutants, monkey (3000 puis 6000 graines, vert), 10 compilations, 6 suites Unity, banc 53/53. **Reste** : revue indépendante en batterie, sur le tag ([ia-guidelines](ia-guidelines.md) §3.7), essai sur la Volvo (les MD5 changent : reflasher la machine et la télécommande ensemble) |
| Norme des channels communs | effectué | interne | tag `test/common-channels-2026-12-07` (branche supprimée après merge) | mergé dans `main` (2026-12-07, `--no-ff`) | interne : pytest 1608, mutants, monkey, 10 compilations, 6 suites Unity, banc 53/53 ([archive](<archives/2026-12 - Common channels.md>)). **Reste** : revue indépendante en batterie, sur le tag |
| Norme des processors | en cours | interne + externe (traction, sur la Volvo) | `processors-rework` | pas mergé | §2, ordre 2 ; WIP processors §5.9. **Fait** (2026-12-13) : la pile d'exécution (une chaîne par sous-système, étages corps / `processing` / `simulation`, lecture des autres chaînes par l'instantané), les blocs (`processors/blocks/`, `config/machines/<type>/blocks/`), les six chaînes de la dumper, `DIRECTION_BUS` honnête, le frein d'inversion à neutre obligatoire avec frein d'urgence (`cb_rev_stick_brake_update`), l'inertie des roues (`traction_update`), essai Volvo concluant. Pytest 1777, `test_processors` 93, `test_chains_volvo` 34, 10 compilations. **Reste** : la boîte, le régime, les sous-vitesses et le régulateur ([WIP Traction](<WIP - Traction.md>) §6), la norme de nommage (§4, ci-dessous), puis la fin du rework : retirer `HAS_INPUT_PROC`, `HAS_SIM_PROC` en interrupteur du builder, la vue 6 du tableau de bord par étage / niveau / thème, étage système et verrou `HALT` |
| Gestionnaire du niveau d'exécution | en cours | interne | `processors-rework` | pas mergé | [WIP RunLevel manager](<WIP - RunLevel manager.md>), né du cliquet de `HALT` (WIP processors §2.11). **Fait** (2026-12-14) : la graine `runlevel_manager.h` (`runlevel_after_halt()`), appelée par `main`. **Reste** : y migrer le suivi et le `switch` de `main.cpp` sans changer de comportement, `HALT` (boucle minimale, `halt_hold` et `RESET` retirés), la clé et les délais |
| Chaîne de simulation | à faire | non | — | — | §2, ordre 3 |
| Feux | à faire | non | — | — | §2, ordre 4 |
| Télécommande | à faire | non | — | — | §2, ordre 5 ; l'embryon 4.0 existe (`3b284d9`) |
| Transports (ESP-NOW d'abord) | à faire | non | — | — | §2, ordre 6 |
| Builder de configuration YAML | à faire | non | — | — | §2, ordre 7, sans WIP |
| Première carte fille : son `HALT` | à faire | non | — | — | §4 ; décidé, à faire avec la première carte fille |
| Logs qui n'attendent jamais | à faire | non | — | — | §4 ; mesuré au levier 0 du link rework |

**Limites du chantier ComBus directions** (trouvées par le monkey, pas causées par lui) :
1. ~~Un coupler sur la carte mère d'un nœud à plusieurs cartes~~ **réglée** (2026-12-06, décision du propriétaire) : une extension prend les couplers de la carte mère (`generate(main_ctx=...)`) : mêmes canaux, mêmes MD5 ; seule la carte mère a le lien, les canaux locaux et la chaîne. Preuves : 7 tests de la règle R11 dans `test_directions.py`, un test du hook, le monkey (contrat identique entre cartes, sans exception).
2. **Un canal `SYSTEM` reçu et produit par personne** (« canal mort », règle 6 de la diffusion) ou un canal `none` déclaré sur une partie des cartes seulement : les cartes n'ont pas le même MD5 `SYSTEM`. Existait avant le chantier ; le build avertit seulement. **Acceptée par le propriétaire (2026-12-06)** : une petite surcharge inutile, rien de mal.

**Procédure de reprise des tests d'une branche** (le détail : [test/README.md](../test/README.md), `CLAUDE.md` § Tests) :
1. Builder : `python -m pytest scripts/combus_builder/tests` ; le monkey à grande échelle : `COMBUS_MONKEY_SEEDS=6000 COMBUS_MONKEY_SEED0=10000`, même commande sur `test_monkey_generation.py`.
2. Compilations : les 10 envs firmware (`volvo_A60H_bruder`, `remotes`, `bench_*`, `test_node_mainboard`), puis les envs de test sans téléverser.
3. Suites Unity sur la carte (COM4 et la carte d'écho en `bench_echo`) : `test_combus_loopback`, `test_peer_link`, `test_remote_link`, `test_one_type`, `test_runlevel`, `test_remote_source`.
4. Banc à deux cartes : `test/two_boards/bench.py --a COM4 --b COM6 A B C`, puis **remettre `bench_echo` sur l'écho** avant de relancer les suites Unity.

## 2. Chantiers suivants (ordre proposé, à valider)

| Ordre | Chantier | Sous-WIP | Pourquoi à cette place |
|---|---|---|---|
| 1 | Norme des channels communs, bibliothèques de processors et de coupleurs types | [ComBus processors](<WIP - ComBus processors.md>) §2.8 | les chantiers suivants reposent sur ces noms |
| 2 | Norme des processors (flags par thème, paquets, redéfinition) | [ComBus processors](<WIP - ComBus processors.md>) | préalable à la chaîne de simulation |
| 3 | Chaîne de simulation (entrées → simulation → sorties `BASE`) | [Simulation chain](<WIP - Simulation chain.md>) | s'appuie sur la norme des processors |
| 4 | Feux | [Light rework](<WIP - Light rework.md>) | consommateur des sorties de la simulation |
| 5 | Télécommande | [Remote firmware](<WIP - Remote firmware.md>) | grande utilisatrice des channels communs |
| 6 | Transports (ESP-NOW d'abord, I2C, CAN, contrat `SYSTEM`) | [Node transports](<WIP - Node transports.md>) | la télécommande et la remorque sans fil |
| 7 | Builder de configuration à partir de fichiers YAML | — (pas encore de WIP) | voir §3 |

## 3. Futur rework sans WIP : builder de configuration YAML

Générer la configuration (dont `platformio.ini`) à partir de fichiers YAML, comme le ComBus Builder le fait pour les `.cb`. Idées à y reprendre :

- un env racine (configuration commune) et un sous-env par carte, mono-carte compris, avec `HAS_RUNLEVEL_MANAGER` sur une seule carte par machine (README du ComBus Builder, §10) ;
- **configuration modulaire** : un fichier par module optionnel (son, lumière : ses ports, ses devices, ses `.cb`, ses mappages de commandes), inclus par un flag `HAS_*` ; les tables des sources de commandes (les mappeurs, `ps4_map.cpp` aujourd'hui) en fragments inclus par flag ; la liste des profils compatibles par type de machine (une pelleteuse ne charge pas une remorque de semi-remorque) ;
- la table des liens d'une carte (`comLinks[]`, aujourd'hui dans son `envCfg.h`) et le paramétrage des `ComDev` du cœur ;
- **`doc/board_architecture.md` à remanier** avec ce rework (décision du propriétaire, 2026-11-11) : le document n'est pas vraiment défini ; il trouvera sa place dans la section configuration YAML et dans la section flags du script. Laissé en l'état d'ici là (catégorie, arbre de configuration, fonctions d'une carte, `PERIPH_` réservé, relevés sur le code).

## 4. En attente, sans chantier

- **Logs qui n'attendent jamais, affichés seulement pour un lecteur** (idée du propriétaire, 2026-11-28 ; cause mesurée au levier 0, voir l'[archive du link rework](<archives/2026-12 - ComBus link rework.md>) §5). Aujourd'hui, `sys_log_*()` écrit chaque ligne sur l'USB série et la boucle attend qu'elle parte : ~9 ms par ligne à 115 200 bauds, des saccades de 11 à 23 ms à chaque changement d'état d'un lien, et ce même sans personne au bout du câble.
  - **Contrainte matérielle** : on ne peut pas savoir qu'un terminal est ouvert. La carte (`esp32dev`) passe par un pont USB-série : le PC ne signale pas l'ouverture du port, et ses lignes DTR/RTS servent au reset. Seule une puce à USB natif (ESP32-S2, S3) le saurait. « Quelqu'un lit » doit donc être **dit par le lecteur** (une touche, comme le tableau de bord pour se suspendre et reprendre).
  - **Solution proposée** : séparer l'enregistrement de l'affichage, et ne jamais attendre le port.
    1. **Toujours enregistrer en RAM** : chaque log dans un tampon circulaire de quelques Ko (quelques µs) ; une copie existe déjà pour la « log tail » du tableau de bord ([debug.h:187](../src/core/system/debug/logging/debug.h#L187)), à généraliser.
    2. **N'afficher que pendant une session de lecture** : sans session, rien ne part sur le port ; une touche de la console l'ouvre, une autre la ferme.
    3. **À l'ouverture, vider le tampon** : le log du boot et les derniers événements, y compris ce qui s'est passé avant qu'on regarde ; ne pas afficher ne fait rien perdre.
    4. **Une écriture qui n'attend jamais**, même en session : n'écrire que ce qui tient dans le tampon d'émission du port (`Serial.availableForWrite()`), le reste attend dans le tampon RAM ; s'il déborde, une ligne « N lignes perdues ». C'est ce point qui supprime les saccades.
    5. **Plus tard** : le même tampon lu par d'autres lecteurs (la télécommande par ESP-NOW, une page web) ; le port série n'est plus qu'un lecteur parmi d'autres.
  - **Ce qui ne change pas** : `DEBUG_SYSTEM` reste le flag de compilation qui fait exister les logs dans le firmware ; la session ne décide que de leur affichage, à l'exécution.
  - **Quand** : après le merge du link rework, ou avec le chantier des transports (ESP-NOW change le chemin chaud des liens). Le module touché : `src/core/system/debug/logging/` (et le tableau de bord, qui partage le port série). Ensuite, mesurer `DEBUG_DASHBOARD` sur la Volvo et rejouer le levier 0.

- **Norme de nommage des bus et des drapeaux** (décidée le 2026-12-13, à appliquer en un commit à part, avant la boîte) :
  - **Bus** : `FAMILLE_[PARTIE_]RÔLE`, la famille étant le sous-système (la chaîne) qui obéit au bus. Le rôle est le suffixe : `_STICK` / `_BTN` l'entrée brute du pilote, `_CTRL` une demande entre sous-systèmes, `_BUS` le mouvement final d'un sous-système, `_PREF` une préférence du pilote (canal BOARD, voir plus bas). Pas de `_` devant le nom : un identifiant `_` + majuscule est réservé en C++ (macros de la chaîne d'outils), et il ne se range pas avec sa famille. Un nom court : trois mots au plus ; les noms sont générés, un renommage se fait par remplacement dans les `.cb`, les chaînes et les tests, vérifié par les suites.
  - **Renommage fait** (2026-12-13) : `SUBGEAR_CTRL` → `GEAR_SUB_CTRL` ; les autres noms du catalogue sont conformes (les `TEST_*` sont des modèles de test, hors règle).
  - **Drapeaux** : `HAS_<DOMAINE>` active le domaine, `HAS_<DOMAINE>_<PARTIE>` précise, toujours avec le domaine en préfixe (`HAS_REMOTE` → `HAS_REMOTE_PS4`, `HAS_COUPLER_*`, `HAS_FAILSAFE_*` : conformes). **Fait** (2026-12-13) : `HAS_BOARD_LINK_FAILSAFE`, `HAS_NODE_LINK_FAILSAFE`, `HAS_VBAT_FAILSAFE` → `HAS_FAILSAFE_BOARD_LINK`, `HAS_FAILSAFE_NODE_LINK`, `HAS_FAILSAFE_VBAT`. **Reste**, à la fin du rework des processors : `HAS_SIM_PROC` → `HAS_PROC_SIM` (et `HAS_INPUT_PROC` retiré), pour ne pas les renommer deux fois ; l'hybride du frein, `HAS_BRAKE_NEUTRAL_HYBRID` (avec la boîte, [WIP Traction](<WIP - Traction.md>)).
  - **Vérifié par le builder** : un `HAS_X_Y` défini sans son `HAS_X` est une erreur, avec un message clair (aujourd'hui rien ne l'impose).
  - **Réglage de pilote** : pas de bus BASE (BASE est le contrat du type de machine). Aujourd'hui un champ de `cfg` constexpr (`maneuver` du frein) ; plus tard un canal BOARD de rôle `_PREF` (`BRAKE_MANEUVER_PREF`), écrit par la source, valeur sûre quand personne ne l'écrit. Le canal : la « live config » ([WIP Remote firmware](<WIP - Remote firmware.md>) §6).
- **Common channels : ce qui reste** (fait le 2026-12-07, voir l'[archive](<archives/2026-12 - Common channels.md>)) :
  - thème `sound` à ajouter au catalogue quand les modules son reviendront.
  - un modèle qui change casse tous ses usages (MD5) : à écrire comme changement cassant dans le journal du build et la doc (règle C10).
- **ComBus directions : ce qui reste** (fait le 2026-12-06, voir l'[archive](<archives/2026-12 - ComBus directions.md>)) :
  - un `boardDirection: downlink` sur un `BASE` (un producteur autre que la carte mère, désigné par `requires` : par exemple `DUMP_ANGLE` sous `HAS_DUMP_SENSOR`, sur la seule extension qui porte le capteur) n'existe pas : un `BASE` est refusé de `requires`. À reprendre au premier cas réel ;
  - **plus tard, à vérifier** : relier deux cartes mères par un coupler pour cumuler deux entrées télécommande (double commande), selon le type (remorque).
- **Première carte fille : son `HALT`** (revue libre 08, constat 1 ; décidé par le propriétaire, 2026-12-03). Aujourd'hui une fille ne réagit pas à son `FAILSAFE_HARD` : la chaîne du runlevel ne tourne que sur la carte mère (`HAS_INPUT_PROC`).
  - **Décidé** : un processeur sur la fille écrit `RUNLEVEL` = `HALT` à chaque cycle où `FAILSAFE_HARD` est vrai (la perte du lien y entre déjà). Il tourne après la réception et le failsafe, avant le `switch` de `main.cpp`. Le canal étant en réception chez elle, ce `HALT` ne part pas sur le lien : la carte mère reste le seul écrivain du nœud.
  - **Sans mémoire** : la fille reprend ce que dit la mère dès que son défaut cesse, même après un faux contact. Le `HALT` tenu jusqu'au reboot est celui de la mère.
  - **Avec ce chantier** : les écritures de `RUNLEVEL` de `main.cpp` (`STARTING` → `RUNNING`, veille, retour à `IDLE`) réservées à son propriétaire (`HAS_RUNLEVEL_MANAGER`).
- **Mettre de l'ordre dans la vue inputs du tableau de bord** (propriétaire, 2026-11-30) : elle est brouillonne ; les `theme` des `.cb` peuvent la structurer (un groupe par thème). Avec, peut-être, une vue **sources** : chaque source, vivante ou non, et celle qui pilote, le pendant de la vue links pour les sources de commandes.
- **Un même type plusieurs fois** dans un ensemble de nœuds (deux remorques, double traction) et deux nœuds de même type en égal à égal : il faudra raisonner sur les instances, plus sur les types ; piste d'un mode « twin » (deux composants qui ne forment qu'une entité). À reprendre avec l'identité des pairs (Node transports §6).
- **Un module qui fait de sa carte la carte mère** (une carte son et lumière pour une petite machine) : ressources minimales à vérifier au démarrage.
- **Renommage de `FAILSAFE_HARD` / `FAILSAFE_SOFT`** (piste `FAILSAFE_HALT` / `FAILSAFE_IDLE`), mis de côté pendant le rework.
- **`include/struct/`** : dossier déprécié, à vider vers les fichiers maîtres des thèmes (avec la norme des processors).
- **Relecture de l'application** (`src/machines/main.cpp`, `envCfg`, processors simulés, `volvo_A60H_bruder.cpp`, `core/system/sound/`, profils de son des types de machine). Y traiter les références restantes à l'ancien `sound_module` : le module lumière (`light_core.cpp`, `light_servo_beacon.cpp` sous `SOUND_NODE`, `neopixel/`, voir [Light rework](<WIP - Light rework.md>)), et des commentaires (`esc_dev.cpp`, `combus_types.h`, `include/struct/uart_struct.h`, `sound_struct.h`).

Le reste du backlog : [deferred_features.md](deferred_features.md) et [roadmap.md](roadmap.md).

## 5. Divers, quand on s'ennuiera

- **Coloration des `.cbchain` par sorte de champ** (propriétaire, 2026-12-18) : une petite extension VS Code locale, une grammaire qui colore les canaux (majuscules), les processeurs et les blocs (`cb_…`), les valeurs d'enum (`Enum::NOM`) et les drapeaux (`HAS_…`). Aujourd'hui `.vscode/settings.json` associe déjà `*.cbchain` au YAML ; les chaînes sont écrites en style bloc, un paramètre par ligne.

