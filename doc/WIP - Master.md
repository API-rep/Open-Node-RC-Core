# WIP - Master

Point d'entrée des chantiers en cours et à venir : **le premier fichier à lire en reprenant le travail**, avant le sous-WIP du chantier visé. Créé le 2026-11-11, à la clôture du ComBus link rework.
Public : le propriétaire et les sessions de travail (humaines ou IA).

Pour reprendre une session : lire ce fichier, puis `CLAUDE.md` et [doc/ia-guidelines.md](ia-guidelines.md) (règles de travail), puis le sous-WIP du chantier en cours. Vocabulaire : [glossaire](glossary.md).

Convention : un sous-WIP (`doc/WIP - <sujet>.md`) est en français tant que son chantier est ouvert ; à la clôture, son contenu utile passe dans la doc du projet, en anglais, et le WIP est supprimé (l'historique reste dans git). Un chantier clos laisse une **archive figée** dans [doc/archives/](archives/) : ce qui a été livré, décidé, laissé de côté et où le reprendre, pour qu'une session neuve reparte sans l'historique de ses conversations.

---

## 1. Chantier en cours

**ComBus directions** (ouvert le 2026-12-06, branche `combus-directions-rework`) : `nodeDirection` dans les couplers, `boardDirection` sur les `SYSTEM`, le `BASE` diffusé de la carte mère vers les extensions (§4, « Le `BASE` du type diffusé dans le nœud »). Règles à valider : [WIP ComBus directions](<WIP - ComBus directions.md>). Pris avant l'ordre 1 du §2, dont il prépare le format.

**Le ComBus link rework est clos et archivé** : [archive du chantier](<archives/2026-12 - ComBus link rework.md>) (livré, revues 08 et 09 closes, limites acceptées, ce qui est repris ailleurs). Mergé dans `main` le 2026-12-05 (`26f5940`, poussé) : le chantier suivant part de `main`. Reste :

- **Doc** : relecture et mise à jour par la session doc, en parallèle du chantier suivant (la liste de ce qui a changé et de ce qui est à revoir lui a été donnée le 2026-12-05).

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

- **Le `BASE` du type diffusé dans le nœud** (décision du propriétaire, 2026-11-29). Depuis le modèle B, `BASE` est le profil du type et ne sort plus du nœud : le lien télécommande a sa propre table (les entrées, jamais le `BASE` du type), les liens entre machines passent par les couplers. Or les 12 canaux `BASE` du dumper sont `downlink_pt`, « reçu d'un autre nœud, puis relayé » : la première moitié ne décrit plus rien, la seconde est en fait une diffusion depuis la carte qui produit les `*_BUS` avec ses chaînes. Ça marche (le builder en fait `uplink` sur la carte `HAS_REMOTE`, `downlink` ailleurs), mais le mot dit le contraire de ce qui se passe.
  - **Décision** : le `BASE` du type est diffusé dans le nœud par défaut, comme un `SYSTEM` : un seul producteur, le miroir sur les autres cartes. Le producteur est **toujours la carte qui acquiert les commandes** (`HAS_REMOTE`), en pratique la carte mère : la règle cachée d'aujourd'hui, rendue explicite. Un producteur déclaré par carte (une extension qui produirait un `BASE`) attendra un cas réel.
  - **Le nœud des couplers** : le `BASE` du type garde un sens entre nœuds à travers les couplers (un canal du type qui porte le nom d'un canal de coupler doit circuler avec lui : la remorque de test reçoit `TEST_BRAKE_BUS` du tracteur, lui envoie `TEST_TILT_ANGLE`). Sur une machine sans télécommande, la carte reliée aux autres nœuds est celle qui porte le lien du coupler, pas `HAS_REMOTE` (aujourd'hui `INTER_NODE_FLAGS` ne connaît que `HAS_REMOTE`).
  - **Décision : deux directions dans le `.cb`** (propriétaire, 2026-11-29), comme le firmware en a déjà deux par canal (`.flow.betweenNodes`, `.flow.betweenBoards`) :
    - **`nodeDirection`** : entre les nœuds, à travers un coupler ; remplace `direction`, même sens qu'aujourd'hui ;
    - **`boardDirection`** : entre les cartes du nœud, vue de la carte mère (`IS_MAINBOARD`) : `uplink`, elle produit et diffuse ; `downlink`, une autre carte produit, elle reçoit. Par défaut `uplink` pour un `BASE` du type.
    - `downlink_pt` disparaît : c'est `nodeDirection: downlink` et `boardDirection: uplink`. `both_pt` n'a plus d'objet.
    - Les modules de commandes ne sont pas concernés : leurs canaux sont `BOARD` (`none`), et le sens du lien télécommande est fixé par `compute_remote_link()`. La question reviendra avec ce que la télécommande reçoit en retour.
  - **Décidé** (2026-11-29) : un `nodeDirection` sur un `BASE` du type qui n'est dans aucun coupler est refusé (pas de direction morte).
  - **Décidé : la télécommande et les couplers sur la carte mère seulement** (2026-11-29). `HAS_REMOTE`, `HAS_REMOTE_*` et `HAS_COUPLER_*` sans `IS_MAINBOARD` sont refusés : la carte mère parle au monde (télécommande, couplers), produit les commandes et tient le runlevel ; les extensions travaillent pour elle. La notion calculée de « carte reliée » (`INTER_NODE_FLAGS`, `is_connected_board()`, `check_single_connected_board()`) laisse place à ce contrôle. Coût : un attelage loin de la carte mère y tire son UART (l'ESP-NOW lèvera la contrainte) ; une machine mono-carte est `IS_MAINBOARD` (à vérifier sur chaque env).
  - **Décidé : le producteur d'un `boardDirection: downlink`** est la carte qui compile le module qui le produit, désignée par `requires` (ex. : `DUMP_ANGLE` sous `requires: [HAS_DUMP_SENSOR]`, sur la seule extension qui porte le capteur). Sans `requires` qui la désigne, un `downlink` que plusieurs extensions pourraient produire est refusé.
  - **Plus tard, à vérifier** : relier deux cartes mères par un coupler pour cumuler deux entrées télécommande (double commande), à vérifier selon le type (remorque).
  - **Coût estimé** : ~1 h de code (parseur, `node_direction()`, `_flow()`), une demi-journée de tests (~45 références à `downlink_pt` dans 7 fichiers pytest) et de doc ; le renommage de `direction` touche tous les `.cb`, la doc et les messages du builder. La Volvo ne change pas à l'exécution : à vérifier par des en-têtes générés identiques.
  - **Quand** : après le merge du link rework ; à rapprocher de la norme des channels communs (§2, ordre 1).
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
