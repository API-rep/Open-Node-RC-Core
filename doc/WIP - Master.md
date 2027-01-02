# WIP - Master

Point d'entrée des chantiers en cours et à venir : **le premier fichier à lire en reprenant le travail**, avant le sous-WIP du chantier visé. Créé le 2026-11-11, à la clôture du ComBus link rework.
Public : le propriétaire et les sessions de travail (humaines ou IA).

Pour reprendre une session : lire ce fichier, puis `CLAUDE.md` et [doc/ia-guidelines.md](ia-guidelines.md) (règles de travail), puis le sous-WIP du chantier en cours. Vocabulaire : [glossaire](glossary.md).

Convention : un sous-WIP (`doc/WIP - <sujet>.md`) est en français tant que son chantier est ouvert ; à la clôture, son contenu utile passe dans la doc du projet, en anglais, et le WIP est supprimé (l'historique reste dans git). Un chantier clos laisse une **archive figée** dans [doc/archives/](archives/) : ce qui a été livré, décidé, laissé de côté et où le reprendre, pour qu'une session neuve reparte sans l'historique de ses conversations.

---

## 1. Chantier en cours

**Les feux attendent la PCA9685** ([WIP Light rework](<WIP - Light rework.md>)) : un module écrit de zéro (décisions du propriétaire du 2026-12-24) ; cahier des charges décidé le 2026-12-26 et 27 ; étapes (a) à (d) faites et **mergées dans `main` le 2026-12-29** (`--no-ff`, tag `test/light-rework-2026-12-29`), la branche `light-rework` gardée ouverte pour l'étape (e) (propriétaire : la PCA9685 arrive dans une semaine, et deux reworks simultanés posent souvent souci). **Revu le 2026-12-29** (propriétaire) : il se termine sur un module PWM externe en I2C, une PCA9685 (commandée le 2026-12-29), premier vrai fournisseur de ports ; la carte son et lumière sort du chantier, elle devient l'épreuve de la norme matérielle (§2, ordre 5).

**Le prochain chantier est le builder de configuration** (§2, ordre 6 ; pas encore de WIP, voir §3) : générer la config des cartes, des machines et des envs depuis des fichiers YAML. Règles de départ (propriétaire, 2027-01-02) : **le YAML est imposé pour les configs** (le C reste pour le code et les tests) ; le builder agit en deux étapes, le YAML vers le C, puis la cohérence de la config machine contre le matériel. La structure matérielle est en place pour lui.

**La norme matérielle est close et archivée** : [archive du chantier](<archives/2027-01 - Hardware ports.md>) (le contrôleur, les ports comme des connecteurs, la refonte de `DcDevice` / `SrvDevice`, le contrôle de la config et l'arrêt net, le rangement de `hw/`). Validation interne verte et essai du camion OK le 2027-01-02 ; mergé dans `main` le 2027-01-02 (`c2b63b9`, `--no-ff`), tag `test/hardware-ports-2027-01-02`, branche supprimée. Les trois docs périmées sont à jour ; l'épreuve prévue (la carte son définie par IA) et les étapes (d) à (f) sont reportées (§3, §4).

**La clé, propriété de la source, est close et archivée** : [archive du chantier](<archives/2026-12 - Key source.md>) (la clé automatique d'une source sans bouton, le 0 qui désactive les délais, `HAS_IGNIT_KEY` retiré). Branche `key-source`, validation interne verte et essais du camion validés le 2026-12-26 ; tag `test/key-source-2026-12-26`.

**La traction simulée et la chaîne de simulation sont closes et archivées** : [archive du chantier](<archives/2026-12 - Traction.md>) (le module traction du cœur, la Volvo A60H sur le camion, le frein en courbe, la valeur sûre codée, le vocabulaire module / bloc). Branche `traction-rework`, validation interne verte et essais du camion validés le 2026-12-24 ; mergé dans `main` le 2026-12-24 (`01f9e07`, `--no-ff`), tag `test/traction-rework-2026-12-24`, branche supprimée.

**La norme des processors et le niveau d'exécution sont clos et archivés** : [archive du chantier](<archives/2026-12 - ComBus processors.md>) (les chaînes `.cbchain`, la pile et l'instantané, les blocs, la protection, `SHUTDOWN`, la clé). Branche `processors-rework`, validation interne verte le 2026-12-19 ; mergé dans `main` le 2026-12-19 (`925f11e`, `--no-ff`), tag `test/processors-rework-2026-12-19`, branche supprimée.
**Le chantier Common channels est clos et archivé** : [archive du chantier](<archives/2026-12 - Common channels.md>) (catalogue de modèles `BASE` dans `src/core/config/combus/channels/`, choisis par les `.mtype` et les couplers). Mergé dans `main` le 2026-12-07, tag `test/common-channels-2026-12-07`.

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
| Norme des processors et niveau d'exécution | effectué | interne + externe (le camion) | tag `test/processors-rework-2026-12-19` (branche supprimée après merge) | mergé dans `main` (`925f11e`, 2026-12-19, `--no-ff`) | interne : pytest 1949, monkey de la génération et des chaînes (6000 graines chacun), mutants, 10 compilations, 8 suites Unity (410 cas), banc 53/53 ; externe : essais du propriétaire sur le camion (clé, refus, faute douce, `SHUTDOWN` par coupure) ([archive](<archives/2026-12 - ComBus processors.md>)). **Reste** : revue indépendante en batterie, sur le tag ; le passage automatique en `IDLE` après 2 min, pas essayé |
| Traction simulée et chaîne de simulation | effectué | interne + externe (le camion) | tag `test/traction-rework-2026-12-24` (branche supprimée après merge) | mergé dans `main` (`01f9e07`, 2026-12-24, `--no-ff`) | interne : pytest 1957, mutants à chaque règle, 10 compilations, 8 suites Unity sur la carte de test ; externe : essais du propriétaire sur le camion, du 2026-12-20 au 2026-12-24 ([archive](<archives/2026-12 - Traction.md>)). **Reste** : revue indépendante en batterie, sur le tag ; la veille automatique sous régulateur, pas essayée |
| Clé, propriété de la source | effectué | interne + externe (le camion) | tag `test/key-source-2026-12-26` (branche supprimée après merge) | mergé dans `main` (2026-12-26, `--no-ff`) | interne : pytest 1957, 10 mutants, 10 compilations, 8 suites Unity sur la carte de test ; externe : essais du propriétaire sur le camion (PS4 en clé automatique, puis firmware normal) ([archive](<archives/2026-12 - Key source.md>)). **Reste** : revue indépendante en batterie, sur le tag ; une vraie source sans bouton de clé |
| Feux | en cours : étapes (a) à (d) mergées, (e) à faire sur la PCA9685 | interne + externe (le camion, au tableau de bord) | branche `light-rework` gardée ouverte pour (e) ; tag `test/light-rework-2026-12-29` | mergé dans `main` (2026-12-29, `--no-ff`), étapes (a) à (d) | interne : pytest 1987, mutants à chaque règle, 10 compilations, 10 suites Unity sur la carte de test (`test_light` 32, `test_chains_volvo` 107, `test_hw_update` 25…) ; externe : le camion, commandes des feux et clignotants vus au tableau de bord (le Volvo n'a pas de sortie de feux). **Reste** : (e) la fin sur la PCA9685 (premier fournisseur de ports, le reste de la librairie essayé dessus), puis un second merge et l'archive ; la doc écrite le 2026-12-29, mergée sans relecture du propriétaire (liste au WIP Light rework) ; l'empreinte `BASE` du dumper a changé (`LIGHT_OFF`) : télécommande et camion à reflasher ensemble |
| Norme matérielle | effectué | interne + externe (le camion) | tag `test/hardware-ports-2027-01-02` (branche supprimée après merge) | mergé dans `main` (`c2b63b9`, 2027-01-02, `--no-ff`) | interne : 10 compilations, un mutant par règle (dont des mutants flashés : l'arrêt net sur chaque refus), 13 suites Unity sur la carte de test (593 cas), pytest 1987 ; externe : le camion flashé, essai du propriétaire OK ([archive](<archives/2027-01 - Hardware ports.md>)). **Reste** : revue indépendante en batterie, sur le tag ; le clignotement de l'indicateur, jamais vu (pas de broche libre sur la carte de test) |
| Télécommande | à faire | non | — | — | §2, ordre 6 ; l'embryon 4.0 existe (`3b284d9`) |
| Transports (ESP-NOW d'abord) | à faire | non | — | — | §2, ordre 7 |
| Builder de configuration YAML | à faire | non | — | — | §2, ordre 8, sans WIP |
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
| 1 | Norme des channels communs, bibliothèques de processors et de coupleurs types | fait ([archive Common channels](<archives/2026-12 - Common channels.md>)) | les chantiers suivants reposent sur ces noms |
| 2 | Norme des processors (chaînes, pile, redéfinition par couche) | fait ([archive](<archives/2026-12 - ComBus processors.md>)) | préalable à la chaîne de simulation |
| 3 | Chaîne de simulation (entrées → simulation → sorties `BASE`), traction simulée | fait ([archive Traction](<archives/2026-12 - Traction.md>)) | s'appuie sur la norme des processors |
| 4 | Feux, fin sur la PCA9685 | [Light rework](<WIP - Light rework.md>) | consommateur des sorties de la simulation |
| 5 | Norme matérielle : ports, capacités, réclamations | fait ([archive Hardware ports](<archives/2027-01 - Hardware ports.md>)) | la télécommande et le builder s'appuient sur elle |
| 6 | Builder de configuration à partir de fichiers YAML | — (pas encore de WIP) | voir §3 ; remonté le 2027-01-02 (propriétaire) : la structure matérielle est en place, le YAML est imposé, et le contrôle au boot attend le builder pour quitter le firmware |
| 7 | Télécommande | [Remote firmware](<WIP - Remote firmware.md>) | grande utilisatrice des channels communs |
| 8 | Transports (ESP-NOW d'abord, I2C, CAN, contrat `SYSTEM`) | [Node transports](<WIP - Node transports.md>) | la télécommande et la remorque sans fil |

## 3. Prochain chantier, sans WIP encore : builder de configuration YAML

Générer la configuration (dont `platformio.ini`) à partir de fichiers YAML, comme le ComBus Builder le fait pour les `.cb`.

**Décidé le 2027-01-02** (propriétaire, à la clôture de la norme matérielle) :
- **le YAML est imposé pour les configs** : les cartes, les ports, les devices, les liens, les envs. Le C reste pour le code (modules, blocs, drivers) et pour les tests (leurs tables factices) ;
- **deux étapes** : le YAML vers le C ; puis la cohérence de la config machine contre le matériel ;
- **les règles du contrôle au boot** (`core/system/hw/check/`, prouvées par `test_cfg_check`) passent au builder, en Python, avec leurs cas en pytest ; `NO_BOOT_CFG_CHECK` devient alors le défaut, puis le contrôle des tables et l'early stage quittent le firmware. Reste au boot la config dynamique (les broches réclamées, les canaux PWM, les expandeurs qui répondent), en arrêt net ;
- **repris de la norme matérielle** ([archive](<archives/2027-01 - Hardware ports.md>) §6) : (d) le profil du contrôleur vérifié (les broches du porteur, les capacités `forbid` et `risk`) ; les **bus** (un bus usager de son port, ses devices chacun à son adresse, deux à la même adresse refusés : le premier cas sera la PCA9685) ; le nombre de canaux PWM contre les devices PWM (une erreur de config, aujourd'hui vue seulement à l'init) ; (f) **la carte son définie par IA** à partir de son schéma, l'épreuve prévue, dans le format du builder.

Idées à y reprendre :

- un env racine (configuration commune) et un sous-env par carte, mono-carte compris, avec `HAS_RUNLEVEL_MANAGER` sur une seule carte par machine (README du ComBus Builder, §10) ;
- **configuration modulaire** : un fichier par module optionnel (son, lumière : ses ports, ses devices, ses `.cb`, ses mappages de commandes), inclus par un flag `HAS_*` ; les tables des sources de commandes (les mappeurs, `ps4_map.cpp` aujourd'hui) en fragments inclus par flag ; la liste des profils compatibles par type de machine (une pelleteuse ne charge pas une remorque de semi-remorque) ;
- la table des liens d'une carte (`comLinks[]`, aujourd'hui dans son `envCfg.h`) et le paramétrage des `ComDev` du cœur ;
- **`doc/board_architecture.md` à remanier** avec ce rework (décision du propriétaire, 2026-11-11) : le document n'est pas vraiment défini ; il trouvera sa place dans la section configuration YAML et dans la section flags du script. Laissé en l'état d'ici là (catégorie, arbre de configuration, fonctions d'une carte, `PERIPH_` réservé, relevés sur le code).

## 3 bis. La norme matérielle : les idées d'origine

**Faites et archivées** ([archive Hardware ports](<archives/2027-01 - Hardware ports.md>)) : les ports comme des connecteurs avec leur capacité, un seul champ « canal » par device, un device sur un port d'une autre famille, les contrôles au boot repris et rangés, le mode par état d'un device. Restent :

- **la norme de connecteur d'un port** (le nombre de broches, le brochage, comme les connecteurs Grove) et son courant maximal : pas faites ;
- **les ports logiques** (`DC_OUT_3`, une config portable d'une carte à l'autre) : écartés pour l'instant (propriétaire, 2026-12-30 : on tente sans) ;
- **`SigDevice`** : à remplacer par la table des rôles sonores du module son, avec le rework du son (décidé le 2026-12-27).

## 4. En attente, sans chantier

- **Norme matérielle : le ménage (e)** (reporté à la clôture, 2027-01-02, [archive](<archives/2027-01 - Hardware ports.md>) §6) : les champs non lus des devices (à implémenter ou retirer) ; le servo en `spec` ; `switch_dev` (`switchDevInit()` jamais appelé) ; les broches sans port (mesure de batterie, interrupteurs) ; les `PinOwner` sans réclamant, `pin_claim_batch()` et `PinDesc` jamais utilisés ; l'ESC (`DcServoSigCfg`, refusé pour l'instant). **La santé du matériel en marche** (`hw_health` proposé) : les pannes découvertes en fonctionnement vers le failsafe, chacune à sa sévérité ; au boot, tout problème reste l'arrêt net.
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
  - **Drapeaux** : `HAS_<DOMAINE>` active le domaine, `HAS_<DOMAINE>_<PARTIE>` précise, toujours avec le domaine en préfixe (`HAS_REMOTE` → `HAS_REMOTE_PS4`, `HAS_COUPLER_*`, `HAS_FAILSAFE_*` : conformes). **Fait** (2026-12-13) : `HAS_BOARD_LINK_FAILSAFE`, `HAS_NODE_LINK_FAILSAFE`, `HAS_VBAT_FAILSAFE` → `HAS_FAILSAFE_BOARD_LINK`, `HAS_FAILSAFE_NODE_LINK`, `HAS_FAILSAFE_VBAT`. **Reste** : `HAS_SIM_PROC` → `HAS_PROC_SIM` et `HAS_INPUT_PROC` retiré, avec les drapeaux de traitement (ci-dessous, « Processors et niveau d'exécution ») ; l'hybride du frein, `HAS_BRAKE_NEUTRAL_HYBRID` (pas fait avec la boîte : l'hybride est aujourd'hui un champ de config du bloc, `hybrid`, vrai par défaut ; à trancher : un drapeau, ou rien).
  - **Vérifié par le builder** : un `HAS_X_Y` défini sans son `HAS_X` est une erreur, avec un message clair (aujourd'hui rien ne l'impose).
  - **Réglage de pilote** : pas de bus BASE (BASE est le contrat du type de machine). Aujourd'hui un champ de `cfg` constexpr (`maneuver` du frein) ; plus tard un canal BOARD de rôle `_PREF` (`BRAKE_MANEUVER_PREF`), écrit par la source, valeur sûre quand personne ne l'écrit. Le canal : la « live config » ([WIP Remote firmware](<WIP - Remote firmware.md>) §6).
- **Processors et niveau d'exécution : ce qui reste** (fait le 2026-12-19, voir l'[archive](<archives/2026-12 - ComBus processors.md>)) :
  - **le failsafe en `.cbchain`** : `in: none` et les `requires` par étape existent ; reste le cas des deux écrivains d'un contributeur (la source en C++ et `cb_or_fn`, qui le réarme), à voir à l'écriture ;
  - **le pilote des sorties simples** : tant qu'il manque, `POWER_SW` est sur le bus sans effet matériel, comme le klaxon. Repris par le chantier des feux (WIP Light rework §3 nonies : les feux, le klaxon et `POWER_SW` deviennent des `DcDevice`, avec un backend GPIO et un `hwUpdate`). Note : `SigDevice` (`sigDev`) n'était pas ce pilote, mais une étiquette de rôle pour l'ancien son ;
  - **la garde de l'extinction volontaire**, refusée tant qu'un nœud est attelé ;
  - **les drapeaux de traitement** : `HAS_INPUT_PROC` ne change rien (il est partout avec `HAS_REMOTE`) et disparaît ; `HAS_SIM_PROC` devient un interrupteur du builder (défini : il génère les sections `simulation` ; absent : le traitement seul), renommé `HAS_PROC_SIM` ;
  - **la vue 6 du tableau de bord** : l'organiser par étage, niveau et thème, et y montrer les blocs (seul leur nombre l'est) ;
  - **le retrait de `layerOk()`** (identité des écritures, `combus_access.cpp`) et **les restes du chemin sans table entre nœuds** (la taille de trame de la vue `BASE`, le comptage `INTER_NODE`, l'attente du MD5 `BASE`, `combus_base_md5.h`) : à retirer avec les protocoles, preuve à part ;
  - **une fréquence par chaîne** (`every: 50ms`), si le besoin se fait sentir ; auditer d'abord les processors qui avancent d'un pas par appel (`cb_sym_ramp`) ;
  - **la passe sur le Doxygen des processors** (des briefs courts et lisibles, fichier par fichier), et le sort des vieilles docs de vision (`processors/~README.md`, `COMBUS_PROCESSORS_ROADMAP.md`, en partie périmées).
- **Common channels : ce qui reste** (fait le 2026-12-07, voir l'[archive](<archives/2026-12 - Common channels.md>)) :
  - thème `sound` à ajouter au catalogue quand les modules son reviendront.
  - un modèle qui change casse tous ses usages (MD5) : à écrire comme changement cassant dans le journal du build et la doc (règle C10).
- **ComBus directions : ce qui reste** (fait le 2026-12-06, voir l'[archive](<archives/2026-12 - ComBus directions.md>)) :
  - un `boardDirection: downlink` sur un `BASE` (un producteur autre que la carte mère, désigné par `requires` : par exemple `DUMP_ANGLE` sous `HAS_DUMP_SENSOR`, sur la seule extension qui porte le capteur) n'existe pas : un `BASE` est refusé de `requires`. À reprendre au premier cas réel ;
  - **plus tard, à vérifier** : relier deux cartes mères par un coupler pour cumuler deux entrées télécommande (double commande), selon le type (remorque).
- **Première carte fille : son `SHUTDOWN`** (revue libre 08, constat 1 ; décidé par le propriétaire le 2026-12-03, **à revoir** : `HALT` est devenu `SHUTDOWN`, l'extinction du nœud, le 2026-12-18, et la perte d'un lien de carte est une faute dure qui éteint le nœud). Aujourd'hui une fille ne réagit pas à son `FAILSAFE_HARD` : la chaîne du runlevel ne tourne que sur la carte mère (`HAS_RUNLEVEL_MANAGER`). La décision ci-dessous parle encore de `HALT`.
  - **Décidé** : un processeur sur la fille écrit `RUNLEVEL` = `HALT` à chaque cycle où `FAILSAFE_HARD` est vrai (la perte du lien y entre déjà). Il tourne après la réception et le failsafe, avant le `switch` de `main.cpp`. Le canal étant en réception chez elle, ce `HALT` ne part pas sur le lien : la carte mère reste le seul écrivain du nœud.
  - **Sans mémoire** : la fille reprend ce que dit la mère dès que son défaut cesse, même après un faux contact. Le `HALT` tenu jusqu'au reboot est celui de la mère.
  - **Avec ce chantier** : les écritures de `RUNLEVEL` de `main.cpp` (`STARTING` → `RUNNING`, veille, retour à `IDLE`) réservées à son propriétaire (`HAS_RUNLEVEL_MANAGER`).
- **La clé, propriété de la source** : fait le 2026-12-26, voir l'[archive](<archives/2026-12 - Key source.md>) (une machine sans clé ne démarrait jamais ; la clé automatique d'une source sans bouton, le 0 qui désactive les délais, `HAS_IGNIT_KEY` retiré). Ce qui reste :
  - **une clé simulée** en `.cbchain`, si un jour le besoin s'en fait sentir : un agrégateur qui écrit la clé selon une commande choisie (un bouton, un stick, l'état « entrées au repos »). `KEY_ACTIVE` a un seul auteur, la chaîne `key`, protégée : une clé simulée écrirait `KEY_BTN`, comme une source.
- **Traction : ce qui reste** (fait le 2026-12-24, voir l'[archive](<archives/2026-12 - Traction.md>)) :
  - **le module comme « link virtuel »** et **la promotion de `BASE` par un module** (un module moteur qui publierait ses bus comme le ferait un nœud lié) : venu de l'archive des processors, pas traité par ce chantier ; à penser avec le module son ;
  - **le régulateur et la veille** : la veille automatique sous régulateur est voulue (l'homme mort, la VACMA des trains). Si le besoin se fait sentir : une alerte avant la coupure (un bip du module son), ou une micro-variation qui relance le délai. À savoir : le délai ne lit que les entrées ; une variation produite par le régulateur ne les touche pas ;
  - **la courbe cubique de `cb_expo`** (un réglage `power: 3`) si la pédale reste trop sèche : aujourd'hui quadratique (1000 ‰), validée sur le camion ;
  - **la doc en anglais simple** (modèle : `doc/processing_chains.md`) : le README du failsafe, `chains.md`, `cbchain_syntax.md`. Questions au propriétaire : renommer le README des processors (« ComBus Processors and Blocks ») ; remplacer « fiche » par « declaration » dans le builder Python (`chains.py`, `proc_sheet.py`, `test_blocks.py`), en un commit à part.
- **Mettre de l'ordre dans la vue inputs du tableau de bord** (propriétaire, 2026-11-30) : elle est brouillonne ; les `theme` des `.cb` peuvent la structurer (un groupe par thème). Avec, peut-être, une vue **sources** : chaque source, vivante ou non, et celle qui pilote, le pendant de la vue links pour les sources de commandes. **Repris le 2026-12-28** (propriétaire : avec les feux, « c'est le bordel ») : des sous-pages par thème (inputs, light…) ; le builder trie les canaux par `theme` mais ne l'écrit pas dans la table du firmware, il faut l'y ajouter. La vue **signals** (touche 5, la table des `SigDevice`) est aujourd'hui la seule vue nommée des feux : la supprimer avec l'arrivée de la sous-page light, pas avant. **Les clignotants** (propriétaire, essai du camion du 2026-12-28) : leurs bus portent le rythme (1,5 Hz), le tableau de bord (200 ms) les échantillonne au hasard, l'affichage est chaotique ; afficher « BLINK » pour un canal qui bat (des fronts dans la dernière seconde) plutôt que ON / off.
- **Un même type plusieurs fois** dans un ensemble de nœuds (deux remorques, double traction) et deux nœuds de même type en égal à égal : il faudra raisonner sur les instances, plus sur les types ; piste d'un mode « twin » (deux composants qui ne forment qu'une entité). À reprendre avec l'identité des pairs (Node transports §6).
- **Un module qui fait de sa carte la carte mère** (une carte son et lumière pour une petite machine) : ressources minimales à vérifier au démarrage.
- **Renommage de `FAILSAFE_HARD` / `FAILSAFE_SOFT`** (piste `FAILSAFE_HALT` / `FAILSAFE_IDLE`), mis de côté pendant le rework.
- **`include/struct/`** : dossier déprécié, à vider vers les fichiers maîtres des thèmes (avec la norme des processors).
- **Relecture de l'application** (`src/machines/main.cpp`, `envCfg`, processors simulés, `volvo_A60H_bruder.cpp`, `core/system/sound/`, profils de son des types de machine). Y traiter les références restantes à l'ancien `sound_module` : l'ancien module lumière (`core/system/light/`) est retiré le 2026-12-28 ([Light rework](<WIP - Light rework.md>)) ; restent des commentaires (`esc_dev.cpp`, `combus_types.h`, `include/struct/uart_struct.h`, `sound_struct.h`).

Le reste du backlog : [deferred_features.md](deferred_features.md) et [roadmap.md](roadmap.md).

## 5. Divers, quand on s'ennuiera

- **Coloration des `.cbchain` par sorte de champ** (propriétaire, 2026-12-18) : une petite extension VS Code locale, une grammaire qui colore les canaux (majuscules), les processeurs et les blocs (`cb_…`), les valeurs d'enum (`Enum::NOM`) et les drapeaux (`HAS_…`). Aujourd'hui `.vscode/settings.json` associe déjà `*.cbchain` au YAML ; les chaînes sont écrites en style bloc, un paramètre par ligne.

