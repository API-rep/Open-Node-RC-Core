# Firmware de la télécommande

Statut : **en cours de rédaction** (document `WIP`), ouvert le 2026-11-01. Sorti du chantier 4 du ComBus link rework : c'est un développement à part entière. Ce qui existe est décrit dans [src/remotes/README.md](../src/remotes/README.md).
Public : le propriétaire et les futures sessions de travail sur la télécommande.
Plan : §1 pourquoi un WIP à part, §2 ce qui existe, §3 point bloquant connu, §4 ce qui reste à construire, §5 feuille de route, §6 questions ouvertes.

Vocabulaire : voir le [glossaire](glossary.md) (nœud, machine, télécommande, coupleur, embase, fiche).

---

## 1. Pourquoi un WIP à part

Décidé le 2026-11-01 : sans firmware de télécommande (config, init, entrées), rien ne peut être essayé sur un véhicule. Continuer le multi-machine ou les entrées depuis le rework des liens reviendrait à coder dans le vide, sans pouvoir déboguer. Ce WIP prend donc la suite de l'embryon 4.0, sur sa propre branche, **après** le merge du rework des liens.

## 2. Ce qui existe (embryon 4.0, commit `3b284d9`)

| Élément | État | Où |
|---|---|---|
| Catégorie du nœud | `IS_REMOTE`, un coupleur y est refusé | `links.node_category()` |
| Type piloté | `-D MACHINE_TYPE_<TYPE>`, erreur sans lui ; `dumper_truck` pour l'instant | `generator._remote_view()` |
| ComBus | les **entrées** du type (`BASE uplink`, sans `requires`) et **aucun miroir** du `BASE` du type, que la machine calcule (ComBus directions, 2026-12-06) ; ni les SYSTEM ni les BOARD du type | `links.remote_channels()` |
| Contrat | le MD5 du lien, propre à ce lien (§3) ; chaque bout annonce son côté et attend l'autre | `links.compute_remote_link()`, `combus::peer::kRemoteLink` |
| Table des machines pilotées | nom, ComBus, lien ; une entrée | `src/remotes/config/driven_machines.h` |
| Lien | entre nœuds, sa propre table, sans appairage ; UART2, GPIO 17 et 16 | `kComDevMachine`, `kPortMachine` |
| Boucle | réception, surveillance, émission | `src/remotes/com/remote_links.*`, `main.cpp` |
| Env | `remotes` : filtre de sources explicite (protocole ComBus, accès, transport, journaux ; ni failsafe, ni batterie, ni runlevel), `INPUT_NONE` | `platformio.ini` |
| Preuves | pytest `test_remote_view.py` ; carte `test_remote_link` : les entrées vues du C++, lien STABLE et vivant sur le strap (la télécommande s'entend elle-même, ce qui ne prouve pas l'accord avec une vraie machine) | |

## 3. Contrat du lien (point bloquant résolu le 2026-11-02, link rework 3.6)

**Le défaut relevé le 2026-11-01** : l'injection d'un coupleur actif change le MD5 `BASE` de la machine (`A8 A7 BC 04` devient `C3 17 65 32`), et la télécommande, qui comparait ce MD5, refusait le handshake.

**La décision** : sur le lien télécommande ne circule que ce que la télécommande envoie. Le lien a sa table et son MD5 (`ComPeerLink`, `kRemoteLink`), et la télécommande ne compare plus le MD5 `BASE`.

- `<type>.mtype` (dossier du type) déclare les coupleurs **supportés** (`couplers: socket, plug`). Ajouter un support est un changement cassant du type ; une instance (`HAS_COUPLER_*`) sans support est une erreur explicite.
- Le contenu du lien : les entrées du type, rien d'autre. Depuis le 2026-12-06, un coupleur ne relaie plus de commande de la télécommande : la machine calcule ce qu'elle envoie à la fiche (`nodeDirection: uplink`) à partir de ses entrées.
- Jamais sur ce lien : ce qu'une fiche émet (`TILT`) et ce que la fiche du type reçoit.
- Les channels de lien ont des **noms génériques** partagés entre coupleurs (`TRAILER_RAMP`, un seul channel, pas d'octet de plus) ; les channels locaux restent préfixés (`FRONT_COUPLER_CMD`).
- Le builder refuse : un même nom en désaccord entre coupleurs (type, valeur, `zeroAt`), deux fiches sur le même channel.

**Reste ouvert** :

- **Qui commande une machine portée laissée autonome** (le trommel tracté, détaché) ? Le choix actuel est prudent : ce que sa fiche reçoit ne passe pas sur le lien télécommande. Un type qui n'a aucune autre commande n'a pas de lien télécommande (`test_trailer`). **Idée farfelue, plus ludique qu'utile pour l'instant, mais qui fonctionne sur le papier (2026-11-02) : l'hybride**, une part de remorque (la fiche, pour les fonctions du coupleur) et une part de machine (le lien télécommande, pour les fonctions autonomes), sans deux sources sur un même channel. Soit les deux parts cohabitent dans un firmware, soit il y a deux firmwares et deux cartes. Une fonction commune aux deux (les feux) passe par deux channels de noms distincts, réunis par une chaîne. Deux firmwares : une fiche au plus par nœud, donc la part machine porte la fiche d'un coupleur interne et la part remorque son embase ; le câble étant permanent, le lien n'a pas besoin d'appairage (`ALWAYS`).
- Le retour de la machine vers la télécommande (télémétrie) ne circule pas sur ce lien. Repris du WIP Simulation chain (clos le 2026-12-24) : un retour d'information (afficher le rapport) serait en lecture seule ; et il faudra dire comment le builder sait que le lien télécommande–machine ne porte que les entrées.
- **Les MD5 ont changé avec la traction** (2026-12-21 et 2026-12-24) : `ENGINE_LOAD_BUS` est entré dans le `BASE` du type, et la dumper a 9 boutons, comme le lien de la télécommande. Sans effet aujourd'hui (la Volvo roule à la manette PS4) ; un futur firmware de télécommande devra être flashé avec celui de la machine.
- Le MD5 `BASE` reste différent sur une machine à coupleur actif : sans effet sur la télécommande, mais la règle « un MD5 par type » ne vaut plus que pour la vue du type.

## 4. Ce qui reste à construire

- **Côté machine** : le lien « remote » (`kRemoteLink`, déjà généré) (un `ComDev` et un `ComDevMap` sur la carte de la Volvo), sans lequel aucun essai n'est possible. La PS4 reste active tant que ce n'est pas fait.
- **Config et init de la télécommande** : carte, broches, `sys_init`, journaux, tableau de bord (la vue « links » s'y greffera : le lien vers la machine y apparaîtra comme les autres).
- **Entrées physiques** (boutons, sticks) et leur mapping par type de machine. Le contrat a bougé avec la chaîne de simulation ([archive Traction](<archives/2026-12 - Traction.md>)) : la télécommande envoie les sticks, la machine calcule les `*_BUS` ; précisé le 2026-11-24 ([sources de commandes](../src/core/system/input/README.md)) : les entrées sont des channels `BOARD` de la carte d'acquisition, `kRemoteLink` les porte et la télécommande a ces entrées pour seuls channels, sans miroir du `BASE` (fait, ComBus directions).
- **Plusieurs machines pilotées** (repris du link rework §2.7) :
  - un espace de noms par type accepté, généré pour l'env télécommande (les mêmes noms existent dans plusieurs types) ;
  - choix à l'exécution par la table des machines pilotées ; la variable d'exécution est l'indice de la machine active ;
  - une instance de ComBus par machine pilotée, rattachée à son lien, en réception comme en émission ;
  - la portée globale reste le ComBus propre du nœud (batterie, failsafe, entrées) ;
  - `combus_links_init()` et `combus_tx_update()` prennent aujourd'hui un seul ComBus : ils passeront à un ComBus par lien (un `static_assert` de `remote_links.cpp` le rappelle) ;
  - la fusion `both_or` (fin de `combus_rx_update()`, depuis `693ff3a`) se fait déjà une fois par bus cible, mais `combus_rx_peer_or()` fait l'OU sur **tous** les liens : avec un bus par machine, il devra ne compter que les liens de ce bus. Il sert aussi au TX (pas d'écho sur un lien). `TODO` dans `combus_rx.cpp`.
- **Sécurité** : le failsafe propre de la télécommande ; la **vraie perte du lien** (le bouton d'attelage reprend sa valeur sûre sans dételer, link rework 3.4e, prouvé seulement par simulation sur une carte).
- **Retour de santé du lien vers la télécommande** (décidé le 2026-11-15) : la télécommande doit connaître l'état de sa connexion à la machine. Ce retour portera aussi les alertes de configuration que la machine détecte à son boot et qui ne sont aujourd'hui que dans son log : la charge d'une ligne (avertissement de 70 à 100 % de son débit, lien refusé au-delà, `combus_link_check()`), et plus largement un lien refusé. Pas de contrôle à la compilation (`static_assert` écarté). Dépend du retour machine → télécommande (§3, reste ouvert).
- **Gabarit de connexion dans le contrat** (piste du 2026-11-19, à décider) : aujourd'hui, la télécommande a sa propre copie du protocole (`kComProtoMachine`, `remotes/config/driven_machines.h`), et la machine aura la sienne. Deux copies peuvent diverger. Une fréquence ou un délai de perte qui ne s'accordent pas font clignoter le lien sans aucun message (banc, levier 5, `a750523`). Piste : déclarer le gabarit (débit, fréquence, délai, grâce) dans le `.cb` du lien et l'inclure dans le MD5 du contrat ; un désaccord devient alors une poignée de main refusée, sans changer la trame. Limites : un débit différent reste indétectable (rien n'est compris ; symptôme : 0 trame, jamais STABLE) ; `ComProtocolCfg` passe du C++ au `.cb`, avec le travail correspondant dans le builder. Le contrôle sur une seule carte existe déjà : `combus_link_check()` refuse un délai ≤ période et avertit sous 3 périodes.
- **La manette PS4 en lien ComBus** : vue de la machine, une manette PS4 ou un récepteur RC **est** une télécommande. Décidé le 2026-11-21, recadré le 2026-11-24 et traité avant l'audit du link rework : chaque source, **la télécommande du projet comprise**, est un module de la carte d'acquisition qui écrit les entrées `BOARD` du type (sous `HAS_REMOTE`) ; le lien de la télécommande n'écrit plus le bus, son module lit le snapshot ; blocage si plus d'une source vivante. Voir [sources de commandes](../src/core/system/input/README.md).
- **Transport radio** : ESP-NOW (link rework, chantier 5) ; une radio par config, le Bluetooth disparaît. **TODO** : le lien télécommande n'a pas d'appairage, donc pas d'appel à `ComPort::setPeer` ; en radio, il lui faudra une identité de pair, sinon une autre télécommande pourrait piloter la machine.

## 5. Feuille de route (proposée, à valider)

| Étape | Livrable | Preuve |
|---|---|---|
| R0 | ~~Trancher le point bloquant du §3~~ fait (2026-11-02) | `test_remote_contract.py`, carte `test_remote_link` |
| R1 | Lien « remote » côté Volvo, config et init de la télécommande, carte réelle | deux cartes : handshake STABLE entre une vraie télécommande et une vraie machine |
| R2 | Entrées physiques, mapping par type | la télécommande pilote la Volvo sur l'établi |
| R3 | Failsafe de la télécommande, perte réelle du lien | la perte met la machine en attente et ne dételle pas |
| R4 | ~~La PS4 en nœud virtuel~~ déplacé dans les [sources de commandes](../src/core/system/input/README.md) (2026-11-21) | une seule source active, blocage sinon |
| R5 | Plusieurs machines (repris de l'ancienne étape 4.1 et 4.2) | une télécommande pilote deux machines |

## 6. Questions ouvertes

- Où définir un `ComDev` entre nœuds partagé par la machine et la télécommande, sans le dupliquer (repris du link rework §4).
- Bibliothèque de channels communs (« patterns », link rework §4) : à concevoir avant les entrées, dont elle serait la grande utilisatrice.
- Thème `remote` : seul `TEST_COUPLER_BTN` l'utilise ; les boutons et sticks existants y passeront avec le WIP Simulation chain.
- Carte matérielle de la télécommande (broches, écran éventuel).
- **Profil de la machine pilotée et drapeaux `HAS_...` (intention du propriétaire, 2026-12-17).** Chaque machine prise en charge aura côté télécommande un petit « cerveau » pour son environnement : les `HAS_...` de la machine y sont hérités, avec les comportements qui en découlent. Conséquence assumée : reflasher une machine impose de reflasher sa télécommande (le MD5 du lien change, §3). **La clé n'est plus un de ces drapeaux** (décision du 2026-12-24, `HAS_IGNIT_KEY` retiré) : toute machine pilotée par une source a le module de la clé, et c'est la source qui dit si la clé est un bouton. Une télécommande avec un bouton de clé l'envoie dans `KEY_BTN` ; une télécommande sans bouton se déclare `autoKey`, et le gestionnaire des sources de la machine tourne la clé à chaque prise de main ([module de la clé](../src/core/system/modules/key/README.md)). `KEY_BTN` reste conditionné par `HAS_REMOTE` seul. Les boutons pourront migrer vers leur module (comme `KEY_ACTIVE`, dans `core/system/modules/key/key_active.cb`), avec une garde de création, une fois le profil de machine défini ici. À ne pas toucher avant, sous peine de désaccord de contrat.
- **« Live config » : un second canal pour les réglages du pilote** (idée du propriétaire, 2026-12-13). Wifi, BT ou ESP-NOW, hors du lien temps réel : il draine ce qui n'est pas critique en temps et propre à un utilisateur (préférences, ex. le mode manœuvre du frein), sans encombrer les BUS classiques. La machine garde ses valeurs constexpr par défaut (sûres), la télécommande les personnalise si elle le permet. Côté machine : un canal BOARD de rôle `_PREF` par réglage (`BRAKE_MANEUVER_PREF`), valeur sûre tant que personne ne l'écrit. À concevoir avec les transports ([Node transports](<WIP - Node transports.md>)).
