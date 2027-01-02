# Archive — La norme matérielle (branche `hardware-ports`)

Document **figé** : il n'est plus tenu à jour. Il garde ce qu'une session neuve doit savoir de ce chantier sans relire ses conversations ni son WIP (supprimé à la clôture). La doc est dans le projet, en anglais : [le matériel](../../src/core/system/hw/README.md) (les devices et leurs ports, les ports de communication, les contrôles au boot), [le contrôleur](../../src/core/system/hw/controllers/controller.h), [les ports](../../src/core/system/hw/board_port.h). L'historique : `git log main..test/hardware-ports-2027-01-02`.

Archivé le 2027-01-02. État : tout est commité et poussé ; la validation interne est verte ; l'essai sur le camion se fait après la clôture (propriétaire). Point de test : le tag annoté `test/hardware-ports-2027-01-02`. Branche ouverte le 2026-12-29 depuis `main` (WIP Master §2, ordre 5 ; propriétaire : « un gros rework, à part, mais nécessaire maintenant »).

**Clos à ce stade** (propriétaire, 2027-01-02) : la structure est en place ; la suite passe au builder de configuration, qui en produira les tables. Les étapes (d) à (f) prévues sont réparties (§6).

---

## 1. Le problème

Une carte décrivait ses ports par famille (`DriverPort`, `ServoPort`, des broches en constantes), sans notion de connecteur. La priorité des broches était l'ordre d'init, contraire à la règle écrite ; des ports déclarés n'étaient jamais réclamés ; l'UART était sur-défini ; les contraintes du contrôleur (entrées seules, strapping, ADC2 et WiFi) n'étaient décrites nulle part ; un refus était un `while (true)` muet, ou une carte qui continuait sans le dire. Et la carte son (l'épreuve prévue) ne se décrivait pas proprement.

## 2. Ce que le chantier a livré

**(a) Le fichier du contrôleur** (`core/system/hw/controllers/`) : la puce, ses broches et leurs capacités (`can`, `forbid`, `risk`), ses porteurs (module, devboard) et leurs broches occupées ; les broches s'écrivent par leur nom (`controller::GPIO32`). Prouvé par `test_controller`.

**(b) Les ports** (`board_port.h`) : une carte est une table de connecteurs (`BoardPort` : le nom sérigraphié, ce que son signal sait faire, `PortCap`, sa nature électrique `LOGIC` ou `POWER`, ce qu'il y a derrière : une sortie de driver DC, des broches directes, un canal d'expandeur). Un device désigne son port et demande ce qu'il lui faut ; le boot vérifie l'accord. Les ports de communication sont posés sur leur connecteur (`ComPortCfg::makeUart("USB", boardPorts[PORT_USB], …)`). Chaque structure va avec son module (`include/struct` se vide).

**La refonte de `DcDevice` et `SrvDevice`** (2026-12-31, cinq sous-étapes) : un device tient en cinq champs d'un seul thème, `{ ID, infoName, channel (DevChannel), spec, port, cfg }`. `spec` (`DcDevSpec`) : type et usage (gardés pour le son), nature de son entrée, montage (`inverted`), mode par état (`HwModeForState`). `cfg` (`DcCfg`) : un variant par sorte de signal, partagé par les devices qui font la même chose (plus de mode clone). L'inversion est le ou exclusif du montage et du port.

**(c) Le boot en deux stades et l'arrêt net** (2027-01-01 et 02) :
- l'**early stage** (`machines/init/early/`), en tête de `setup()` : le port de debug, puis le contrôle de toutes les tables avant toute init (`core/system/hw/check/` : la table des ports, un connecteur un usage, chaque device DC, chaque servo, chaque lien), tous les refus à la fois ;
- l'**arrêt net** (`check/cfg_halt.h`) : `setup()` ne rend jamais la main, la liste des refus réaffichée toutes les 5 s, l'indicateur d'erreur de la carte qui bat (trois éclats, une pause), sans redémarrage par le watchdog ;
- l'**indicateur d'erreur**, déclaré en clair dans le fichier de la carte (`ErrIndicatorPin`, `ErrIndicatorActiveHigh`), **sur une broche à lui, qu'aucun port n'utilise, ou absent** (propriétaire, 2027-01-02 : « franc, dédié ; ça évitera des surprises ») ; pris par l'early stage et tenu, éteint, pendant tout le fonctionnement. L'`ESP32_8M_6S` n'a pas de broche libre (la LED de la devboard est sur GPIO2, la commande de M-4B) : aucun indicateur ;
- **à l'init, la config dynamique** (les broches réclamées, les canaux PWM distribués, les expandeurs qui répondent) : tout problème est aussi un arrêt net (propriétaire, 2027-01-02). Les devices et les liens réclament en `critical` ; un canal PWM manquant est une erreur de config (la config demande plus que le contrôleur n'a) ; un expandeur absent, aussi l'arrêt net ;
- `NO_BOOT_CFG_CHECK` retire le contrôle du firmware (3 432 octets).

**Le rangement** : `check/` (tout le contrôle au boot) ; `dev/` par famille (`dc/`, `srv/`, `sig/`, `switch/`) ; `Board` et `boardCfg` retirés (une carte se décrit par des noms : `boardPorts[]`, `PORT_COUNT`, `comPorts[]`, `ErrIndicatorPin`) ; `esc_dev`, `hw/drv.h`, `shaker_dev.cpp` supprimés.

## 3. Décisions et pistes écartées

| Écarté | Pourquoi | Remplacé par |
|---|---|---|
| Un canal `HW_FAULT` qui tient la machine en `IDLE` pour une config fausse | une config fausse ne se lève que par un reflashage ; elle ne doit même pas atteindre `IDLE` | l'arrêt net en early stage |
| Une troisième sévérité de failsafe, `FAILSAFE_BOOT` | « ça commence à faire beaucoup » | l'arrêt net |
| Un canal ComBus pour l'alerte de l'early stage | le ComBus et `loop()` viennent trop tard | l'indicateur piloté en direct |
| Une fiche `BoardIndicator` par port, avec son contrôle et son en-tête | une seconde implémentation pour une LED (propriétaire : « 10 fichiers pour une bêtise ») | deux constantes en clair |
| L'indicateur sur une broche partagée avec un port (la LED de la devboard, GPIO2, la commande de M-4B), rendu à son usager | deux usagers de la même broche, source de surprises | une broche dédiée, ou pas d'indicateur |
| Traiter l'indicateur comme un device `LIGHT` (ou `BUZZER`) | l'indicateur doit marcher quand les tables sont fausses ; la LED de la devboard n'est pas derrière le connecteur M-4B | le pilotage direct ; un device `FIRMWARE_ALERT` en marche, plus tard, si besoin |
| Sauter le device sur un problème à l'init (un expandeur absent, plus de canal PWM), puis le failsafe par un module de santé | un canal PWM manquant est une erreur de config, pas une panne ; le propriétaire préfère l'arrêt net pour l'expandeur absent | l'arrêt net |
| La réservation de toutes les broches des ports en fin d'early stage (un usager réclame par son port) | avec le contrôle en place, elle ne détectait rien de plus, pour une centaine de lignes dans `pin_reg` | le pin claim tel quel, un conflit en arrêt net |
| `boardCfg`, fiche unique de la carte | jamais lu avant l'étape (c) ; un second accès aux mêmes tables | des noms, choisis par `boards.h` |
| Un dossier `check/` dans chaque thème | il demandait de découper `dev/` d'abord ; souvent un seul fichier | un seul dossier `check/` |
| Les noms `props` (« Monsieur Propre »), `policy` | lecture | `spec`, `HwModeForState` |

Le contrôle reste au boot **jusqu'au builder** du matériel (propriétaire, 2027-01-01) : aucune table matérielle n'est encore générée. Puis (2027-01-02) : **le YAML est imposé pour les configs** (le C reste pour le code et les tests) ; les règles de `check/` passeront au builder, en Python, et le contrôle comme l'early stage quitteront le firmware.

## 4. La validation

Interne, à chaque sous-étape : les 10 envs, un mutant par règle (dont des mutants flashés sur le Volvo), les suites Unity sur la carte de test (MAC `e8:6b:ea:f6:ee:50`), le Volvo flashé (`config check OK`, `INIT COMPLETE`). Pour (c) : `test_cfg_check` (12 cas) ; les arrêts nets flashés (un device sans canal, deux usagers sur un port, un conflit vu par le registre, la benne sur M-1A contrôle coupé), chacun avec un seul boot et la liste réaffichée. Validation de clôture : voir le message du commit de clôture (10 envs, 13 suites Unity, pytest).

## 5. Limites acceptées

- Le clignotement de l'indicateur n'a été vu que par ses tests (le rythme, le registre des sorties de la puce) : la carte de test n'a pas de broche libre pour lui.
- La raison d'un lien refusé est au log de `combus_link_check()`, filtrée par les flags de debug ; l'arrêt net en garde le nom seulement.
- Deux liens sur un même UART (l'un en TX, l'autre en RX) sont refusés par « un connecteur, un usage » ; aucune config réelle ne le fait.
- **Les bus ne sont pas encore connus du contrôle** : « un connecteur, un usage » refuse deux usagers sur un port, quels qu'ils soient. Un bus (I2C) peut porter plusieurs devices, chacun à son adresse (propriétaire, 2027-01-02) : le bus sera l'usager du port, ses devices des usagers du bus, et deux devices à la même adresse un refus. Aucun usager de bus n'existe encore ; le premier sera la PCA9685 (étape (e) des feux).
- Pas de contrôle de la broche de l'indicateur : fausse, elle ne clignote pas, le log reste.

## 6. Ce qui est repris ailleurs

Au [WIP - Master](<../WIP - Master.md>) :
- **le builder de configuration** (remonté après ce chantier) : le YAML imposé ; deux étapes (le YAML vers le C ; la cohérence machine contre matériel) ; les règles de `check/` en Python ; `NO_BOOT_CFG_CHECK` par défaut, puis l'early stage retiré ; **(d) le profil du contrôleur** vérifié (les broches du porteur, les capacités `forbid` et `risk`) y trouve sa place ;
- **les bus** (§5) : un bus usager de son port, ses devices à leur adresse, pour le builder et pour l'étape (e) des feux ;
- **le ménage (e)** : les champs non lus des devices (à implémenter ou retirer), le servo en `spec`, `switch_dev` (`switchDevInit()` jamais appelé), les broches sans port (vbat, interrupteurs), `PinOwner` sans réclamant, `pin_claim_batch()` et `PinDesc` jamais utilisés, l'ESC (`DcServoSigCfg`, refusé pour l'instant) ;
- **(f) la carte son**, l'épreuve prévue (définie par IA à partir de son schéma) : elle se fera dans le format du builder ;
- **la santé du matériel en marche** (`hw_health` proposé) : les pannes découvertes en fonctionnement (un expandeur qui tombe, une puce qui ne répond plus) vers le failsafe, chacune à sa sévérité. Au boot, tout problème est l'arrêt net.

## 7. Reprendre

Le tag `test/hardware-ports-2027-01-02` est le point de test. Le camion (`f8:b3:b7:44:81:78`) n'a pas encore ce code : l'essai du propriétaire suit la clôture. La branche `light-rework` (gardée pour l'étape (e) des feux, sur la PCA9685) : `pin_reg.cpp` a changé par ses deux `while (true)` passés à l'arrêt net, le chemin de son include ; `port_provider.h`, une ligne de doc. Un device sur un expandeur non inscrit arrête maintenant la carte à l'init.
