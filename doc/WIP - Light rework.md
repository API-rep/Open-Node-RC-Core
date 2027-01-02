# WIP - Light rework

Cahier des charges du **module de feux**, à écrire avant tout code. Ouvert le 2026-10-27 comme simple état des lieux (ComBus link rework, lot « sécurité », S3, brique 2) ; repris comme cahier des charges le 2026-12-26, après la clôture de la traction et de la clé.
Public : le propriétaire, qui décide, et les sessions de travail.

**Principe** : le module s'écrit **de zéro, ou presque**. L'ancien code (avril 2026, `src/core/system/light/`) traîne des restes du projet d'origine, le néopixel entre autres ; on ne le ressuscite pas. Il sert seulement de liste de besoins (annexe A). Le module neuf suit la philosophie du projet, au sens du [README des modules](../src/core/system/modules/README.md) : des chaînes, des blocs, des calculs partagés, des parties optionnelles par flag, une config par machine. L'ancien `src/sound_module` et les envs `sound_node_*` ne reviennent pas non plus.

Les points se tranchent un par un, avec le propriétaire, dans l'ordre du §1. Chaque décision est datée.

**État au 2026-12-29 : les étapes (a) à (d) sont mergées dans `main`** (`--no-ff`, tag `test/light-rework-2026-12-29` sur le dernier commit de la branche). Décision du propriétaire : merger maintenant, la PCA9685 n'arrivant que dans une semaine et deux reworks simultanés posant souvent souci. **La branche `light-rework` reste ouverte** pour l'étape (e), la fin sur la PCA9685 ; elle repartira de `main` à sa reprise. Le WIP reste ouvert, l'archive viendra avec la fin de (e).

---

## 1. Les questions, et où on en est

| # | Question | État |
|---|---|---|
| 1 | Le matériel : qui pilote les sorties des feux | **décidé** (2026-12-26), §2 |
| 2 | Le partage des rôles : qui calcule l'état d'un feu, qui fait le rendu ; comment le module parle à ses sorties | **décidé** (2026-12-26), §3 |
| 2 bis | L'activation : un module compilé partout et latent, activé au boot s'il trouve ses sorties ; port déclaré ou scan | **décidé** (2026-12-26), §3 bis |
| 2 ter | L'attelage : une remorque, ses feux | **décidé** (2026-12-26), §3 ter |
| 2 quater | La norme des feux : un jeu de canaux au catalogue, une base et des surcouches | **décidé** (2026-12-26), §3 quater |
| 3 | Le contenu de la norme : la base « 13 broches » et les surcouches | **décidé** (2026-12-26), §3 quater |
| 3 bis | Les feux du dumper, le rendu, le matériel des sorties | **décidé** (2026-12-26), §3 quinquies |
| 3 ter | Les sorties : `LightDev`, devices fonctionnels, capacité par port, `hwUpdate` | **décidé** (2026-12-27), §3 nonies |
| 3 quater | Les packs de canaux : la forme, les sortes, l'ordre entre nœuds | **décidé** (2026-12-27), §3 decies |
| 4 | La commande : les boutons, les modes, ce qui est automatique (stop, recul, warnings) | **décidé** (2026-12-26), §3 sexies, boutons de la PS4 compris |
| 5 | Le comportement à chaque run level, dont R1 face à `SHUTDOWN` | **décidé** (2026-12-26), §3 septies |
| 6 | Les effets et leurs réglages : clignotement, xénon, fondus | **décidé** (2026-12-26), §3 octies |
| 7 | La preuve : ce qu'on teste sans le matériel, puis avec | **décidé** (2026-12-26), §3 octies |

## 2. Le matériel (décidé le 2026-12-26)

Les feux d'une machine se pilotent de **trois façons**. Le module doit les accepter toutes ; la config de la machine choisit.

| Cas | Qui pilote les sorties | Pour | Contre |
|---|---|---|---|
| A | **le processeur de la carte mère**, sur ses propres IO | rien à ajouter, pas de lien | souvent limité par le nombre d'IO libres |
| B | **le processeur d'une carte d'extension** (le futur « sound module », son et lumière), sur ses propres IO | beaucoup d'IO, le son et la lumière ensemble | une carte de plus, un lien de carte |
| C | **un module externe**, branché à la carte mère ou à une carte d'extension par un bus (I2C, série…) | ajoute des sorties à n'importe quelle carte | un composant et un bus de plus |

**Le cas C a deux formes :**
- **un expandeur d'IO** (type MCP23017, en I2C) : un composant passif, que la carte qui le porte pilote registre par registre ;
- **une puce programmée pour cette tâche** (un ATtiny, ou une autre) : son firmware est compilé depuis le projet, comme celui d'une carte. Avantage : un backend uniforme, puisque le firmware de la puce s'adapte. Dans ce cas, **le principe du lien entre cartes est à réutiliser** (le lien, son contrat, sa perte et ses valeurs sûres), plutôt qu'un protocole à part.

**Ce que ça impose au module :**
- le même module de feux doit tourner sur la carte mère comme sur une carte d'extension (A et B) ;
- ses sorties ne sont pas forcément des IO du processeur qui le fait tourner (C) : il lui faut une couche de sortie abstraite (question 2) ;
- la perte d'un lien (B, ou C avec une puce programmée) doit amener les feux à un état sûr connu, comme toute perte de lien du projet.

## 3. Le partage des rôles (décidé le 2026-12-26)

**Le module de feux tourne sur la carte (`BOARD`) qui porte ses sorties**, ou leur backend : la carte mère dans le cas A, la carte d'extension dans les cas B et C (la carte sur laquelle le module externe est branché). Il y fait **tout le processing** : l'intention (quel feu, quand) et le rendu (quel effet, quel rythme).

```
carte mère          commandes, run level, traction  ─► BASE et SYSTEM, diffusés
   │ lien de carte
carte auxiliaire    module de feux : l'intention ET le rendu  ─► LightDev ─► devices (§3 nonies)
   │ I2C / série
module lumière      sorties seules : un expandeur, ou une puce qui applique des niveaux
```

- **La carte mère ne fait rien de spécifique aux feux** : elle publie l'état de la machine. La carte des feux a déjà tout ce qu'il lui faut, sans rien ajouter : le `BASE` (`BRAKE_BUS`, `DIRECTION_BUS`, `TRACTION_BUS`, les canaux de feux…) est diffusé de la carte mère vers les extensions, et les canaux `SYSTEM` (`RUNLEVEL`, `FAILSAFE_*`) entre les cartes du nœud. C'est le principe du projet : un consommateur lit à l'aveugle.
- **Le module externe n'est jamais qu'une sortie** : un expandeur recopie des états ; une puce programmée reçoit des niveaux de sortie par un lien du projet. Écarté : calculer l'intention sur la carte des commandes et le rendu ailleurs (le module serait coupé en deux, et la diffusion le rend inutile).
- **La couche de sortie** : une chaîne de feux nomme un feu, sans savoir si c'est une broche du processeur ou un canal d'une puce programmée. C'est la table des `LightDev`, reliée aux devices fonctionnels du projet (§3 nonies).
- **Les effets avec une puce programmée** (décidé le 2026-12-26 ; la question ne vaut que pour une puce qui ajoute des sorties à une carte, pas pour le Volvo, dont la carte auxiliaire allume ses LED sur ses propres IO). Les effets se calculent **sur la carte qui fait tourner le module** ; la puce reçoit des **niveaux de sortie** à la cadence du lien (16 sorties d'un octet à 50 Hz : presque rien). La puce garde **un firmware unique**, sans config de machine : toute la config des feux reste à un endroit. Une seule aide, générique, dans la puce : **un lissage** d'une trame à la suivante (à 50 Hz, un fondu de 60 ms ne ferait que trois marches). Exception : le néopixel (§3 quinquies), dont la puce pilote elle-même les LED adressables, à partir des consignes RGB.

## 3 bis. L'activation (décidé le 2026-12-26)

**Le module de feux est compilé par défaut, mais latent, sur chaque carte** (idée du propriétaire). Ses chaînes tournent même sans sorties : elles calculent l'état des feux, et un `LightDev` sans device relié au boot ne pilote rien. Il n'y a donc pas de mécanisme « module actif / inactif » dans le moteur des chaînes : ce qui se décide au boot, c'est **quels backends de sortie sont présents**. Un drapeau d'état (« feux présents »), publié au boot, servira au tableau de bord et plus tard à la télécommande.

**La détection, selon le backend :**
- **cas A, les IO de la carte** : rien à sonder, les sorties sont présentes par déclaration dans la config de la carte ;
- **un IC sans firmware** (un expandeur type MCP23017) : **un port déclaré** dans la config de la carte (un bus I2C et ses adresses possibles). Au boot, une requête I2C : une réponse vaut présence, et le module s'active sur ce backend. Faible comme identité (un autre composant peut répondre à la même adresse), suffisant pour un composant passif ;
- **un IC compilé du projet** (un ATtiny…) : d'abord un port déclaré, comme l'expandeur, et la poignée de main du lien du projet, qui donne une identité forte (le MD5 du contrat dit la compatibilité). **Plus tard** (idée du propriétaire) : **un scan des IO, de type découverte**, que ces puces rendent possible (elles savent répondre et se décrire) : une plus-value du projet, sur un matériel propre à son environnement. Écarté pour l'instant : un scan aveugle des ports (des octets envoyés sur un UART inconnu, une broche qui sert à autre chose).

**Au boot seulement** : brancher à chaud reste risqué électriquement (« à chaud, ça reste chaud »), et une réinitialisation en marche complique tout. Une puce sur un lien du projet profite déjà de la reconnexion des liens après une perte.

**La config des feux reste celle de la machine**, compilée : la détection active des sorties, elle ne décrit pas les feux. Un module plus petit que prévu laisse ses sorties manquantes muettes ; avec une puce programmée, le MD5 du contrat l'aurait refusé.

## 3 ter. L'attelage (décidé le 2026-12-26)

**Une remorque attelée est un autre nœud**, pas une carte d'extension du camion. La règle du §3 s'applique chez elle : **son module de feux tourne sur la carte de la remorque qui porte ses sorties**. Le camion ne calcule rien pour les feux de la remorque.

- **Ce qui passe par l'attelage** : un coupler est déjà la norme d'un lien, comme une prise standard ([test_coupler.cb](../src/core/config/couplers/test_coupler/test_coupler.cb)) : ses canaux sont des modèles `BASE` du catalogue, choisis dans le `.coupler` avec leur sens (`nodeDirection`) ; un canal que le type de la remorque ne connaît pas est injecté chez elle, à sa valeur sûre. Pour les feux, c'est la **prise 7 ou 13 broches** d'une vraie remorque, en ComBus : le coupler déclare les canaux qui passent du camion vers la remorque (`LIGHTS_BUS`, `INDICATOR_*`, `HAZARDS_BUS`, `BRAKE_BUS`, `DIRECTION_BUS` pour le recul) ; la remorque en fait le rendu avec son propre module.
- **La sécurité** : le lien d'attelage a déjà sa perte et ses valeurs sûres. Si la remorque perd le camion, ses canaux de feux retombent à leur valeur sûre, et son propre failsafe décide (la question 5).
- **Une remorque passive** (sans processeur, des LED câblées par la prise) n'est pas un nœud : ses feux sont des **sorties du module de feux du camion** (sa carte mère ou sa carte d'extension), des `LightDev` du camion comme n'importe quelle LED du camion. La prise n'est alors qu'un connecteur de fils.

## 3 quater. La norme des feux (décidé le 2026-12-26)

**Idée du propriétaire** : définir les feux d'un véhicule par une **norme**, comme la prise 7 ou 13 broches d'une remorque, écrite une fois et reprise par chaque type, au lieu de redéfinir le jeu de feux à chaque machine.

- **Un jeu de canaux nommé au catalogue** (une liste de modèles `BASE`), avec deux utilisateurs : le `.mtype` d'un type, pour ses propres feux, et le coupler d'une remorque, pour sa prise. Le module de feux du camion et celui de la remorque lisent ainsi le même jeu. Écarté : un coupler fictif pour les feux du véhicule (un coupler porte un attelage, un état « attelé », un contrat de lien : du poids mort sans lien). Le builder ne sait pas encore reprendre un jeu entier (un `.mtype` liste ses modèles un par un) : une petite évolution du catalogue.
- **La norme porte les commandes, jamais les états des lampes** : les commandes des feux (`LIGHTS_BUS`, `INDICATOR_LEFT_BUS`, `INDICATOR_RIGHT_BUS`, `HAZARDS_BUS`…) et l'état de la machine utile aux feux (`BRAKE_BUS`, `DIRECTION_BUS`, déjà au `BASE`). Chaque module de feux en déduit lui-même le stop et le recul. Cohérent avec le §3 : la carte mère ne calcule rien pour les feux, et une remorque nœud reste autonome.
- **Une base commune et des surcouches optionnelles** : la base (la « prise 13 broches ») est la **compatibilité minimale**, toujours entière ; les surcouches (gyrophare, feux de travail…) sont des jeux optionnels, pris ou non selon le type. Un canal sans lecteur reste à sa valeur sûre.
- **Les options côté attelage** (propriétaire) : elles sont déclarées sur la carte mère, et incorporées au jeu de canaux de son côté du lien ; la remorque les prend en charge ou non.
- **Le `BASE` reste le contrat d'un type** : une machine précise ne choisit pas ses canaux, seulement les feux qu'elle câble (ses `LightDev`, §3 nonies). Un gyrophare non câblé laisse son canal sans sortie.

**Deux principes** (propriétaire, 2026-12-26) :
- **idéologique** : la base est compatible avec la prise 13 broches du monde réel (ISO 11446), une norme compréhensible de tous ;
- **architectural** : d'autres bus optionnels se greffent au lien, pour une délégation complète des traitements au module concerné, sur la carte mère ou sur une extension.

**La base** (compatibilité minimale, toujours entière), en commandes :

| Canal | Ce qu'il dit | Existe ? | Broche équivalente |
|---|---|---|---|
| `LIGHTS_BUS` | feux de position | oui | position G et D |
| `INDICATOR_LEFT_BUS`, `INDICATOR_RIGHT_BUS` | clignotants | oui | clignotants |
| `HAZARDS_BUS` | warnings | oui | (les deux clignotants) |
| `FOG_REAR_BUS` | antibrouillard arrière | à créer | antibrouillard |
| `BRAKE_BUS` | le frein ; le module en déduit le stop | oui (traction) | stop |
| `DIRECTION_BUS` | le sens ; le module en déduit le recul | oui (traction) | recul |

L'alimentation après contact est le run level (diffusé entre les cartes d'un nœud ; pour une remorque, voir la question 5) ; la détection est l'état « attelé », qui existe déjà dans le coupler.

**Les surcouches**, toutes déclarables sur le lien d'attelage (propriétaire) : `light_front` (codes, phares, appel de phares), `light_beacon` (le gyrophare), `light_work` (les feux de travail), `light_cab` (l'éclairage de la cabine : propre au tracteur, mais gérable par le module de feux et de son, donc déclaré aussi sur le lien).

**Le sens des bus** :
- **la base** : son sens est fixé par défaut par la norme (du véhicule tracteur vers la remorque), selon la convention de sens en vigueur ;
- **les surcouches** : leur sens est donné par la config de la machine, selon d'où vient la commande (de la télécommande, calculée d'après d'autres bus, etc.).

**La négociation des options sur l'attelage** (décidé le 2026-12-26). Le problème : un lien vérifie à la poignée de main que les deux côtés ont le même contrat (MD5) ; une option d'un seul côté le ferait refuser, et casserait la compatibilité minimale. Ce qui existe : les **canaux candidats** du lien entre nœuds ([handshake/README.md](../src/core/system/combus/protocol/handshake/README.md), « Candidate Channels ») : des canaux ajoutés après les stables ; si les deux bouts ont les mêmes candidats, le lien passe tout (mode *next*), sinon les stables seuls (mode *stable*), les candidats restant à leur valeur par défaut ; la négociation choisit le mode, jamais le contrat, et ne fait jamais tomber le lien. Décidé, en deux temps :
- **d'abord, les options de l'attelage sont les candidats du lien** : rien à écrire dans le protocole, la base est garantie. La limite, documentée : c'est tout ou rien (un camion à quatre options et une remorque à deux retombent sur la base seule) ; règle simple : une remorque qui veut une option les prend toutes ;
- **plus tard, si le besoin se fait sentir, des options en groupes** : chaque surcouche avec sa propre empreinte, la poignée de main annonce la liste des groupes, le lien passe leur intersection. Une évolution du protocole, à faire avec le chantier des transports ou de l'attelage. Elle sépare aussi deux usages que les candidats mêlent aujourd'hui : les options et les changements de version d'un firmware.

## 3 quinquies. Les feux du dumper et le rendu (décidé le 2026-12-26)

**Le Volvo prend les quatre surcouches** (`light_front`, `light_beacon`, `light_work`, `light_cab`), rendues par sa carte auxiliaire de son et de lumière : sa carte mère est déjà bien prise. Un cas d'école deux en un : le module sur une extension, et le contrat d'attelage complet.

**Les signaux en numérique, les traitements en analogique** : les commandes de la norme restent numériques (« position », « stop »…). Les niveaux sont du rendu, réglés dans la config des sorties de la carte des feux : une même LED rouge à 30 % pour la position et à 100 % pour le stop, la sortie prenant le niveau le plus fort des commandes qui la concernent. Un canal analogique ne se justifierait que pour une commande qui porte elle-même un niveau (un variateur), aucune aujourd'hui.

**L'exception : la centrale clignotante sur la carte mère**, sous des conditions strictes de timing. Comme sur un vrai camion (la centrale est dans le tracteur, la prise 13 broches porte le clignotement lui-même), un seul générateur de rythme : le camion, sa carte auxiliaire et la remorque sont synchronisés par construction.
- `INDICATOR_LEFT_BUS` et `INDICATOR_RIGHT_BUS` portent **le rythme**, pas la demande ; `HAZARDS_BUS` reste la commande, et la centrale allume les deux clignotants ;
- un seul générateur, sur la carte mère ; un front arrive avec au plus une trame de retard (quelques dizaines de ms, invisible à 1,5 Hz) ; à la perte du lien, la valeur sûre éteint le clignotant ;
- c'est **le seul traitement de feux de la carte mère** : tout le reste suit le §3.
- À préciser à la question 6 : la période, et ce que « strict » demande au lien (sa période d'émission face à la période du clignotant).

**L'effet xénon** : oui, un petit bloc d'effet à l'allumage (une montée et un scintillement) sur la carte des feux.

**Le néopixel : par le cas C**, une puce programmée qui pilote elle-même les LED adressables et reçoit les consignes RGB par un lien du projet : le timing des WS2812 (à la microseconde, coupé par les interruptions du Bluetooth de l'ESP32) y est réglé par construction. C'est l'idée générale d'un firmware plutôt qu'une puce propriétaire : la maintenance est plus facile à long terme. Écarté pour l'instant : les WS2812 pilotées par la carte qui fait aussi tourner le Bluetooth (l'instabilité de l'ancien module).

**Le matériel : un firmware compilé uniquement** (propriétaire). Le prix d'une puce programmable et celui d'un pilote PWM passif (PCA9685) sont proches ; les LED adressables imposent de toute façon une puce de commande sur une remorque ; et les remorques auront besoin du Wi-Fi (ESP-NOW). On simplifie donc le concept : **le cas C ne garde que la puce programmée**, et cette puce sera un ESP32, comme pour le module son actuel. Les expandeurs passifs (MCP23017, qui ne fait de toute façon que allumé / éteint, PCA9685) sortent du concept ; le §3 bis garde leur détection par port déclaré comme piste, pour le jour où il en faudrait un.

**La capacité des sorties** (remarque du propriétaire) : c'est le **port** qui a une capacité, `ONOFF` (allumé / éteint seulement) ou `PWM` (niveaux, fondus, xénon), et chaque feu dit ce qu'il demande (position et stop sur une même LED : `PWM` ; xénon : `PWM` ; un voyant : `ONOFF`). Les canaux de la norme restent numériques : ni le bus ni le device n'ont de capacité, seulement le port. Le détail et la vérification : §3 nonies.

## 3 sexies. La commande (décidé le 2026-12-26)

**Deux sources pour un canal de la norme** (propriétaire) :
- **piloté par la télécommande** : une entrée du pilote (un `_BTN`) arrive par la source de commandes, et une chaîne de la carte mère en fait le canal de la norme ;
- **émulé** : une chaîne calcule le canal à partir d'autres bus, sans le pilote (la centrale clignotante, un clignotant automatique au braquage, un gyrophare quand la benne bouge…).

Dans les deux cas, c'est une chaîne, seule autrice de son bus : un modèle de chaîne au cœur, qu'une machine remplace par sa propre copie (le remplacement par couche). Une commande peut combiner les deux : le bouton du clignotant (télécommande) entre dans la centrale clignotante (émulée), qui écrit le rythme.

**Les feux comme indicateurs d'état** (propriétaire) : oui, les feux peuvent signaler certains états de la machine (une faute, le démarrage…). Ce sont des entrées de plus du module de feux, lues sur la carte des feux dans les canaux `SYSTEM` diffusés (`RUNLEVEL`, `FAILSAFE_HARD`, `FAILSAFE_SOFT`), jamais dans un contributeur (R2). Le détail de ce qu'ils montrent, et leur priorité sur les commandes, est la question 5.

**Les boutons de la PS4 du dumper** (décidé le 2026-12-26). Pris : les deux sticks de gauche, le stick droit en vertical (la benne), L2, ROND, TRIANGLE, OPTIONS, SHARE, les quatre flèches, CARRÉ. Libres : CROIX, L1, R1, le pavé tactile, R2 (gâchette analogique), le stick droit en horizontal, PS. Écartés : L3 et R3 (appuyer sur un stick le fait bouger : la leçon du régulateur), PS (un appui long éteint la manette).

**Revu le 2026-12-27, plus simple** (propriétaire : « j'oublierais les réglages s'il y en a trop ») : **la CROIX, c'est les feux**, et elle sert de **modificateur** (le « Alt » d'un clavier) pour les flèches.

| Geste | Effet |
|---|---|
| CROIX tapée seule | les feux allumés ou éteints, au dernier niveau choisi |
| CROIX + HAUT | le niveau au-dessus |
| CROIX + BAS | le niveau en dessous |
| CROIX + DROITE | le gyrophare, allumé ou éteint |
| CROIX + GAUCHE | les feux de travail, allumés ou éteints |
| CROIX + L1 / CROIX + R1 | le clignotant gauche / droit à la main (ajouté le 2026-12-28) |

- **Les niveaux** : position → croisement → route (les feux de route seuls, pas l'antibrouillard). Le cycle s'arrête aux deux bouts, sans passer par « éteint » : éteindre, c'est taper la CROIX ; les feux se rallument au niveau quitté.
- **Les clignotants** : automatiques, émulés par la centrale clignotante (le côté qui tourne clignote quand la direction dépasse un seuil, et s'arrête au retour au centre) ; à la main en plus depuis le 2026-12-28 (CROIX + L1 / R1, voir la centrale clignotante plus bas).
- **Les warnings** : sur une faute douce seulement.
- **L'antibrouillard arrière** : pas de commande, il reste à sa valeur sûre.
- **Libres** : L1 et R1 seuls, le pavé tactile, R2, le stick droit horizontal.

**Le modificateur, dans le mapper des sources** (pas dans les chaînes) : une seconde couche de la table, active tant que la CROIX est tenue (`PS4_UP` y devient une commande de phares au lieu de `CRUISE_UP_BTN`). Les chaînes ne savent rien du modificateur. Deux règles de sûreté :
1. **une entrée garde sa couche tant qu'elle est tenue** : la couche est choisie à l'appui (lâcher la CROIX en tenant HAUT laisse HAUT dans la couche des phares jusqu'à son relâchement) ;
2. **la CROIX tapée seule garde son action** : tenue avec une flèche, elle n'est qu'un modificateur (le principe « mod-tap » des claviers programmables).

**Généralisé en matrice de commandes** (propriétaire, validé le 2026-12-27) : jusqu'à 4 modificateurs par table, chaque ligne porte le masque des modificateurs à tenir, la ligne dont le masque est exactement celui tenu à l'appui est choisie. « Tapé seul » au sens strict : un modificateur tenu à l'appui de n'importe quel autre bouton de la table (une ligne choisie ou non, un autre modificateur) ne donne pas d'impulsion à son relâchement. Un bouton déjà tenu avant le modificateur ne compte pas : HAUT tenu, puis CROIX tapée, HAUT reste sur la vitesse et la CROIX donne son impulsion (propriétaire, 2026-12-27). Le dumper n'utilise que la CROIX.

**La matrice est propre à une source** (question du propriétaire, 2026-12-27 : une PS4 et une télécommande ESP-NOW DIY sur la même machine) :
- les modificateurs sont déclarés dans la table du mapper de la source (`ps4_map.cpp`), jamais ailleurs : une autre source ne les voit pas ;
- la télécommande du projet a son propre mapper, celui de son lien (`kRemoteLink`, généré par le builder), sans modificateurs : un bouton dédié y arrive directement sur son entrée (`BEACON_BTN`…) ; si elle veut des combinaisons, elle les fait dans son firmware ;
- **le contrat commun, ce sont les entrées du type** (`LIGHT_UP_BTN`…) : les chaînes de feux ne savent pas d'où vient l'appui ;
- **un `_BTN` est un appui momentané** : la chaîne en fait une bascule ou un pas. Un interrupteur à levier sur une télécommande DIY devra envoyer un appui, ou passer par un autre canal d'état (le même cas que `KEY_BTN`). Rien à lier aux liens.

**Les chaînes de commande** (décidé le 2026-12-27, l'étape (c)) :
1. **le run level éteint les commandes dans les chaînes de la carte mère** : une remorque est un autre nœud, sans le `RUNLEVEL` du camion, elle ne lit que la prise. Allumé en `STARTING`, `RUNNING`, `TURNING_OFF` ; éteint ailleurs, un niveau inconnu compris (R3). En `IDLE`, une option de la config d'un bloc (`keepInIdle`, éteinte par défaut) garde ce qui était allumé, comme un véhicule garé : les feux de position seuls pour l'interrupteur. Le signal de démarrage (feux atténués en `STARTING`) reste au module de feux : c'est un effet de rendu ;
2. **les niveaux sont cumulatifs** : position = `LIGHTS_BUS` ; croisement = `LIGHTS_BUS` + `LOW_BEAM_BUS` ; route = les trois avec `HIGH_BEAM_BUS`. La cabine suit les feux de position (`cabWithLights`, allumé par défaut) ;
3. **trois chaînes du module** (`core/system/modules/light/`) : `light_switch` (bloc `light_switch_update` : l'interrupteur, les niveaux, la cabine), `beacon` et `work_lights` (un bloc commun `light_toggle_update` : une bascule et le run level). Une machine remplace la seule chaîne qu'elle veut (un gyrophare quand la benne bouge, sans toucher aux phares). `cb_btn_toggle_fn` ne suffit pas : il ignore le run level.
Les boutons agissent à tout niveau (l'interrupteur du tableau de bord bouge contact coupé), seule la sortie suit le run level. Un bouton déjà appuyé au boot n'est pas un appui. Les chaînes sont sous `HAS_LIGHT_MANAGER` : un type sans les entrées des feux ne les a pas.
Essai du camion le 2026-12-28 (propriétaire) : « ça semble OK pour les lumières, à confirmer avec un hardware adéquat ». Vu au tableau de bord : le Volvo n'a **aucune sortie de feux** ; ses entrées `LIGHTS_BUS`, `INDICATOR_*_BUS`, `HAZARDS_BUS` sont des `SigDevice` (des étiquettes de rôle, `volvo_A60H_bruder.cpp`), pas des `DcDevice`. Le message du commit `ea75d97` dit le contraire à tort.

**La centrale clignotante** (décidé le 2026-12-28) : la chaîne `flasher` (bloc `light_flasher_update`), seul générateur du rythme du nœud, lit `STEERING_BUS`, `INDICATOR_LEFT_BTN`, `INDICATOR_RIGHT_BTN`, `FAILSAFE_SOFT`, `RUNLEVEL`, écrit `INDICATOR_LEFT_BUS`, `INDICATOR_RIGHT_BUS`, `HAZARDS_BUS` ; sous `HAS_FAILSAFE` et `HAS_REMOTE`.
- **les clignotants à la main** (propriétaire, après l'essai du camion : l'automatique seul est « moyennement intuitif ») : CROIX + L1, CROIX + R1 (L1 et R1 seuls sont « des places de choix » pour si peu ; CROIX + stick écarté, le stick gauche est la direction ; le clic du stick écarté, il le fait bouger). Un appui allume son côté, le même l'éteint, l'autre côté bascule ; annulation après le virage (au-delà de 40 % de son côté, puis sous 20 %), comme un vrai camion ; par-dessus l'automatique, sous les warnings. Les modes, à la config (propriétaire) : `indicators: FlasherMode::BOTH` par défaut (l'automatique tant qu'on ne touche à rien, la main par-dessus), `AUTO` (les boutons ne font rien), `MANUAL` (pas d'automatique) ; un seul côté bat à la fois, hors warnings ;
- les clignotants automatiques : au-delà de 40 % d'un côté pendant 300 ms, arrêt sous 20 % (propriétaire) ; le braquage positif est la droite, `inverted` inverse ; en `STARTING`, `RUNNING`, `TURNING_OFF` seulement ;
- les warnings sur faute douce, par-dessus les clignotants, en `IDLE` aussi ; `runAtFailsafe` (vrai par défaut, propriétaire) les coupe. La perte de la manette est une faute douce : les warnings battent tant qu'elle n'est pas connectée (accepté) ;
- le rythme : 1,5 Hz, moitié allumé, le premier éclat tout de suite.
- **Le contrôle de timing des liens, fait le 2026-12-28** (étape (e), propriétaire : « autant traiter ça maintenant ») :
  - **pourquoi** : le clignotant passe sur le lien comme un simple allumé / éteint, recopié par les autres cartes. Rien ne dérive (seule la carte mère compte le temps), mais un front attend la trame suivante : un retard de 0 à une période, **différent à chaque front**. Un retard fixe serait sans effet ; un retard qui varie rend les éclats irréguliers ;
  - **la règle, déduite de la centrale** (pas un chiffre dans le `.cb` : essai de `maxPeriodMs` abandonné, propriétaire : « moche et ne rime pas à grand-chose ») : le retard qu'un lien peut ajouter est une part de la phase la plus courte du clignotant (l'éclat ou la pause), `linkJitterPermil` de `LightFlasherCfg`, 25 % par défaut : 83 ms à 1,5 Hz. Un rythme plus rapide demande des liens plus rapides, sans rien écrire ailleurs ;
  - **la vérification** : au boot, sur la carte mère, chaque lien qui envoie un clignotant, contre cette limite ; le réglage est lu dans la chaîne `flasher` elle-même (`chains_find_block()`), donc la copie d'une machine compte. Un avertissement, jamais un refus ([light_flasher_links.h](../src/core/system/modules/light/light_flasher_links.h)) ;
  - **sous le coude** (propriétaire, si la vérification de la config ne suffit pas) : mesurer la vraie gigue des liens du côté qui reçoit (le plus long écart entre deux trames, comme un jeu affiche son ping et sa gigue) ; elle verrait aussi une trame perdue ou une boucle lente.

**Les automatismes du dumper** (émulés) :
- le stop et le recul, déduits de `BRAKE_BUS` et de `DIRECTION_BUS` par le module de feux ;
- les clignotants automatiques, et les warnings sur faute douce (la centrale clignotante) ;
- **l'éclairage de cabine** allumé avec les feux de position ;
- les feux de travail automatiques quand la benne bouge : écartés pour commencer.

**`cb_btn`** : les déclencheurs explicites `ON_SHORT_RELEASE` et `ON_LONG_RELEASE` (à côté de `ON_RELEASE`, qui couvre aujourd'hui le relâchement long avec un `holdMs`) sont **remis à plus tard** : le mod-tap du mapper les rend inutiles ici. À ajouter le jour où une chaîne en aura besoin (propriétaire : « logiquement, `ON_LONG_RELEASE` devrait exister aussi »).

## 3 septies. Le run level et les états (décidé le 2026-12-26)

**Les feux à chaque niveau** :

| Niveau | Feux |
|---|---|
| `IDLE` (contact coupé) | tout éteint ; les feux de position laissés allumés par le pilote, comme un véhicule garé, sont un choix de la config de la machine |
| `STARTING` | un signal de démarrage (l'ancien code atténuait les feux pendant le démarreur, comme la chute de tension d'un vrai camion) |
| `RUNNING` | les commandes et les automatismes, normalement |
| `TURNING_OFF` | comme `RUNNING`, le temps de l'arrêt |
| `SLEEPING` | tout éteint |
| `SHUTDOWN` | **tout éteint** |

**En `SHUTDOWN`, tout s'éteint par diffusion** (propriétaire ; R1 abandonnée). Un clignotement laisserait croire que toutes les parties du véhicule restent alimentées : c'est trompeur. La carte des feux reçoit `RUNLEVEL` = `SHUTDOWN` par la diffusion `SYSTEM`, ou perd le lien avec la carte mère, une faute dure qui éteint aussi son nœud : le même résultat, sans rythme de secours à écrire.

**Les warnings sont réservés à la faute douce** (`FAILSAFE_SOFT`) : elle renvoie la machine en `IDLE`, arrêtée mais vivante, le sens même des warnings (« véhicule arrêté, attention »). La carte mère tourne encore : la centrale clignotante (§3 quinquies) en fait le rythme et le diffuse.

**La priorité**, du plus fort au plus faible :
1. `SHUTDOWN` : tout éteint, quoi que demandent les commandes ;
2. la faute douce : les warnings, par-dessus les clignotants du pilote ; le reste suit le niveau (`IDLE`) ;
3. le niveau (le tableau ci-dessus) ;
4. les commandes du pilote et les automatismes.

**R3 suit** : un run level hors de l'énumération prend la case la plus sûre, désormais « tout éteint ».

## 3 octies. Les effets et la preuve (décidé le 2026-12-26)

**Les réglages par défaut** (propriétaire) : les valeurs ci-dessous sont les réglages par défaut des blocs du module, **personnalisables par la config d'un type ou d'une machine** (la config de sa chaîne, comme les autres réglages du projet).

| Effet | Par défaut | Note |
|---|---|---|
| Clignotant | 1,5 Hz (90 par minute, la norme routière), rapport 50 % | |
| Timing de la centrale | le lien émet au moins 4 trames par demi-période du clignotant (une trame toutes les 80 ms au plus à 1,5 Hz), vérifié au build | la condition stricte de l'exception (§3 quinquies) : un front qui arrive en retard, et variable, rendrait le clignotant irrégulier. Les liens actuels tournent bien plus vite : un garde-fou |
| Niveaux | position 30 %, stop 100 %, croisement 60 %, route 100 % | à essayer sur le matériel |
| Xénon | à l'allumage, un flash bref, puis une montée en environ 1 s, avec un léger scintillement | |
| Fondu (incandescence) | 50 à 100 ms à l'allumage et à l'extinction | |
| Signal de démarrage | les feux atténués à 50 % pendant `STARTING` | |

**Le gyrophare : un modèle extensible**, deux types :
- **« motif »** : des LED rendues par le module (le double flash de deux LED déphasées, une rotation sur plusieurs LED) ;
- **« externe »** : un appareil du commerce qui fait son propre effet. Le module ne lui envoie que son **alimentation** (une sortie allumé / éteint) et son **mode** (des impulsions sur une sortie servo, une impulsion par mode suivant). L'appareil part de son mode 1 à la mise sous tension ; le module compte les impulsions pour arriver au mode voulu. Il est donc un `SrvDevice` sur un `ServoPort`, la pile des servos du projet (la bibliothèque ServoCore), relié à son `LightDev` (§3 nonies). Le gyrophare du Volvo est de ce type ; il n'utilise aujourd'hui que son mode 1, et s'allume au boot avec l'alimentation : la sortie d'alimentation suffit pour commencer.

**Le gyrophare externe, repris le 2026-12-28** (propriétaire : « dommage de se passer d'une fonctionnalité ») :
- **le mode devient une commande de la norme** : `BEACON_MODE` (analogique, 0 = éteint, 1 à N le mode demandé), au pack `light_truck`, ajouté dès l'étape (d) (changer un pack plus tard change le MD5 des liens) ;
- **chaque module de feux amène ses propres gyrophares au mode demandé**, en comptant ses impulsions ; **plusieurs gyrophares par carte, aux configs différentes** (nombre de modes, impulsion, attente) : une ligne de `LightDev` chacun. Un gyrophare qui a moins de modes que la demande prend son dernier mode. Deux gyrophares du même camion reçoivent la même consigne ; la phase de rotation, elle, n'est pas synchronisable (chaque appareil a son horloge) ;
- **l'alimentation n'est sans doute pas commutable** (propriétaire) : pas de recalage par coupure ; un calage par impulsions au boot, en boucle ouverte, comme l'ancien code (5 impulsions au boot, 1 pour allumer, 4 pour éteindre : l'hypothèse d'un cycle de 5 états, à vérifier). Le risque assumé : une impulsion perdue décale le mode jusqu'au prochain boot ;
- **le protocole réel reste à mesurer** (largeurs d'impulsion, attente, nombre de modes, comportement à la mise sous tension ; une sortie servo ou une sortie PWM simple, « on verra au codage ») : un banc `bench_beacon` quand le gyrophare sera câblé ; le geste de changement de mode se décide alors ;
- **plus tard** : un « plus petit commun » des modes entre l'attelage et le lien (le mode qu'un camion et sa remorque savent tous deux faire), avec la négociation des options.

**La preuve** :
1. **sans le matériel**, sur la carte de test : les chaînes de la norme (la centrale clignotante, les automatismes, la priorité des états) et le module de feux en simulation, une suite Unity comme `test_chains_volvo` ;
2. **avec la carte auxiliaire** : la liaison avec la carte mère, la détection au boot, le rendu réel des LED ;
3. **avec une remorque** : pas possible aujourd'hui. Si besoin, le module son sera configuré en remorque temporaire pour les essais de l'attelage et de la négociation des options.

## 3 nonies. Les sorties : `LightDev` et devices fonctionnels (décidé le 2026-12-27)

**Le constat** : `SigDevice` (`sigDev`), que ce WIP et le WIP Master prenaient pour un pilote de sorties, n'en est pas un : c'est une **étiquette de rôle** sur un canal (« ce canal est le klaxon »), sans port, créée pour l'ancien interpréteur du son ([sig_dev.h](../src/core/system/hw/dev/sig_dev.h)). Il reste tel quel jusqu'au rework du son. Le projet range déjà son matériel en **couples port / device** : `DriverPort` / `DcDevice` (un moteur), `ServoPort` / `SrvDevice` (un servo) ; le port est ce que la carte offre, le device ce que la machine y branche, avec le canal qui le commande.

**Les feux sont des `DcDevice`** (idée du propriétaire) : un `DcDevice` est une charge en courant continu, pas seulement un moteur. Le modèle l'avait prévu : `DcDevType::SOLENOID`, `DcDrvSignal::PWM_ONE_WAY` (unidirectionnel, sans broche de sens), `DevUsage::SIG_LIGHT`, `SIG_HORN`, `SIG_BEACON` ; et un `DriverPort` réduit à sa broche PWM se décrit déjà. Ce qui s'ajoute :
- `DcDevType::LIGHT` ;
- pour une LED à niveaux, DcMotorCore en unidirectionnel (`attach(pwm, -1)`), qui fait même le fondu matériel (`accelToSpeed`, le fondu des LEDC de l'ESP32), sa zone morte (`setMargin`) mise à zéro ;
- pour une sortie allumé / éteint (un relais, le klaxon, `POWER_SW`, une LED sans niveau), **un backend GPIO simple** : DcMotorCore prendrait un des 16 canaux LEDC, que les moteurs et les servos se partagent ;
- le gyrophare « externe » à impulsions est un `SrvDevice` sur un `ServoPort` (la pile des servos) ; le néopixel passe par une puce programmée (§3 quinquies).

**La capacité est une propriété du port** : derrière un même connecteur, il peut y avoir un pont en H (`BIDIR_PWM`, un moteur), un MOSFET sur une broche PWM (`PWM`, une LED) ou un MOSFET ou un relais sur une broche simple (`ONOFF`). La config de la carte dit ce que chaque port sait faire ; le device dit ce qu'il demande ; **l'init vérifie l'accord et choisit le backend**, au boot, comme `checkDrvHwConfig()` pour les moteurs (la règle du projet : pas de `static_assert` sur la config, une alerte ou un blocage au boot). Un seul `DcDevice`, donc : son traitement dépend du port relié, pas d'une sorte de device. Une sortie PWM de trop fait échouer sa demande à PwmBroker, et le boot le dit.

**Les `LightDev` : la vue par feux** (idée du propriétaire : ne pas disperser les feux selon leur technologie). La config des feux de la machine est **une seule table**, une ligne par feu : son rôle (stop, clignotant gauche…), ce qu'il demande (`ONOFF`, `PWM`), ses réglages d'effet (niveau, fondu, xénon) et **sa liaison au device fonctionnel** qui le réalise (un `DcDevice`, un `SrvDevice`, plus tard un canal de puce programmée). La liaison se fait **au boot, une fois** (capacité vérifiée), sans coût en marche. Le passage du niveau réutilise le mécanisme des moteurs : le module écrit le niveau de chaque feu dans un canal `BOARD` qui lui est propre, et le `DcDevice` de la LED a ce canal pour `comChannel`. Le module ne connaît que ses `LightDev` ; la technologie reste rangée avec les moteurs et les servos (registre des broches, PwmBroker, conflits).
- **Plus tard, avec le builder de configuration YAML** (WIP Master §3) : les feux décrits une seule fois en YAML, et le builder génère la table des `LightDev` et les devices fonctionnels ; la vérification de capacité passe alors au build. La table des `LightDev` est exactement ce que le builder produira : rien ne sera jeté.

**Le `hwUpdate`** (idée du propriétaire) : l'application des devices sort de `main()`. Aujourd'hui, `main()` applique tous les `dcDev` en `RUNNING` seulement, et les arrête, endort ou désactive dans tous les autres niveaux ; il convertit le bus en vitesse signée (−100 à +100), ce qui ferait sortir à 0 une LED à mi-niveau. Un seul `hwUpdate` parcourt les devices et applique à chacun son backend, sa conversion (signée centrée pour un moteur, de 0 à 100 % pour une LED, numérique pour un relais) et **sa politique de run level** (un moteur en `RUNNING` seulement ; un feu à tous les niveaux sauf `SHUTDOWN`, la priorité des états étant dans les chaînes de feux ; `POWER_SW` justement en `SHUTDOWN`). `main()` ne garde que les transitions du run level, à comportement identique pour les moteurs et les servos.

**Pensé pour la future norme matérielle** (propriétaire) : les feux se font maintenant, mais dans l'optique de la normalisation des ports (WIP Master §3 bis, le gros rework matériel, sans doute l'hiver prochain), pour en faciliter la migration. Concrètement : la capacité est portée par le port, les devices et les `LightDev` désignent leurs ports par un identifiant qui pourra devenir un nom logique de port (`DC_OUT_3`), et rien dans le module de feux ne dépend d'une broche.

**Deux couches** (2026-12-27, remarque du propriétaire : une API générale ne doit pas porter un nom « DC ») : `hw_update` ne connaît que les modes et les politiques ; un **backend par famille** de devices (`HwBackend` : `enter(idx, mode)`, `apply(idx, bus)` ; `HwBackends` en porte un par famille, `dc` aujourd'hui, `srv` plus tard) sait réaliser chaque mode sur son matériel et lire son bus. Le backend DC (`dc_backend`) traduit les modes en verbes de pilote (`DcDrvOps` : stop, sleep, wakeup, enable, disable, run) ; ce qu'un matériel ne sait pas faire est le choix de son backend (un servo ne dort pas, sauf à couper son alimentation, si une carte le permet un jour). Le mode « désactivé » s'appelle `STANDBY` : l'Arduino de l'ESP32 définit déjà une macro `DISABLED`.

**Une dette à retirer à la clôture** : `PATCH_MOTORS_FORCE_SLEEP`, le patch de diagnostic qui laisse tous les moteurs endormis, est gardé dans la politique des moteurs (`RUNNING` en `SLEEP`) ; à supprimer une fois le `hwUpdate` prouvé sur le camion (propriétaire : « ça sent le bricolage »).

**L'étape (a) du chantier**, faite le 2026-12-27 :
1. `hwUpdate`, avec la politique de run level par type de device, à comportement identique pour les moteurs (commit `6c576fd`, essai du camion : rien ne change) ;
2. la capacité des ports (`PortCap` : `TWO_WAY_PWM`, `ONE_WAY_PWM`, `ON_OFF`, `SERVO_SIG`, un masque, sans lien avec la famille du port), `DcDevType::LIGHT`, `DcDrvSignal::ON_OFF` et la sortie GPIO simple, un canal numérique optionnel (`digitalChannel`) pour un device `ON_OFF` commandé par un bus numérique (commit `74cf27a`, non-régression du camion) ;
3. le remplacement de la politique par device (`DcDevice::policy`), avec `kHwAlwaysPolicy` (piloté à tous les niveaux, `SHUTDOWN` compris) ;
4. **`POWER_SW`** : un modèle commenté dans la config du Volvo (un `DcDevice` `ON_OFF`, `kHwAlwaysPolicy`, sur un `DriverPort` posé sur la broche d'un connecteur servo à 3 broches, provisoire en attendant la norme des ports). Pas câblé sur le camion : il n'est pas utilisé aujourd'hui, et le rail servo n'y est pas alimenté.

**L'étape (c), faite le 2026-12-28** : la matrice de commandes du mapper (`9b15d7a`), les chaînes de commande des feux (`ea75d97`), la centrale clignotante automatique et à la main (`9b2236c`). **Les essais réels des étapes (d) et (e) attendent le module son défini en matériel et câblé à la carte mère** (propriétaire, 2026-12-28) : le Volvo n'a aucune sortie de feux aujourd'hui.

**L'étape (d), décidée le 2026-12-28** (propriétaire : « la base est bonne ») :
1. **le rendu est du code système et une table**, pas des chaînes : `light_update(bus)`, juste avant `hw_update`, parcourt la table des `LightDev` de la carte (une ligne par feu, l'idée du propriétaire) ; une carte sans table ne fait rien (le module latent) ;
2. **une ligne** : un nom, les **rôles** que sert la lampe avec un niveau chacun (position, stop, recul, clignotant gauche ou droit, croisement, route, antibrouillard, gyrophare, travail, cabine), un **effet** (aucun, fondu, xénon), **son canal de sortie** (un canal `BOARD` analogique propre, que lit son `DcDevice`). La sortie prend le plus fort des rôles actifs ;
3. **le stop** : `BRAKE_BUS` au-delà de 5 % (réglable) ; **le recul** : `DIRECTION_BUS` négatif ; dans les niveaux de marche seulement ;
4. **le run level dans le module aussi** : tout éteint en `SLEEPING`, `SHUTDOWN`, un niveau inconnu ; en `IDLE`, ce que disent les commandes ; **le signal de démarrage** (50 % en `STARTING`) : **en suspens** (2026-12-28), `STARTING` ne dure aujourd'hui qu'une boucle (`main()` écrit `RUNNING` aussitôt) ; sa durée viendra de la séquence de démarrage, sans doute fixée par le son (propriétaire), et le signal se code avec elle ;
5. **les effets** : le fondu (60 ms par défaut), le xénon ; jamais sur un clignotant (il porte le rythme) ;
6. **le gyrophare externe** : son mode par impulsions (ci-dessus, §3 octies). **Fait le 2026-12-28, sur les hypothèses de l'ancien code** (propriétaire : coder le compteur maintenant, les réglages se corrigeront à la mesure) :
   - une table de gyrophares dans `LightCfg` (`LightBeacon`), à côté des lampes ; sans limite de nombre : l'état des lampes et des gyrophares est alloué une fois au boot, à la taille de la table, comme les drivers des moteurs (propriétaire : pas de limite sans raison matérielle) : un nom, ses modes (4), la durée d'une impulsion (100 ms haute, autant basse), les impulsions de calage au boot (5), son canal de sortie (un canal `BOARD`, lu par son device servo : 0 en bas, le haut de l'échelle pendant l'impulsion) ;
   - l'appareil parcourt un cycle de modes + 1 états (éteint, puis 1 … N), un pas par impulsion. Le rendu connaît l'état supposé et envoie les impulsions qui manquent, une à une, en boucle ouverte. Avec les défauts : 5 impulsions au boot (un tour, retour à éteint), 1 pour allumer, 4 pour éteindre, comme l'ancien code ;
   - la consigne : `BEACON_MODE` (au moins 1) tant que `BEACON_BUS` est allumé et que le run level allume les commandes ; sinon éteint. Une demande au-delà de ses modes prend son dernier mode ; une consigne qui change en route est suivie, recalculée après chaque impulsion ;
   - **la durée d'une impulsion (100 ms) est une supposition** : la valeur de l'ancien code (`SrvBeaconDwellMs`) venait de la config du module son retiré et n'est dans aucun commit. Tout est à mesurer avec `bench_beacon` ;
   - la preuve : 8 tests dans `test_light`, deux gyrophares aux configs différentes ;
   - **reste** : le device servo qui lit le canal (la pile des servos n'est pas encore dans `hw_update`), et le geste de changement de mode, à décider avec le vrai protocole ;
7. **le nettoyage** : l'ancien module (`src/core/system/light/`, `dumper_truck/light/`) et `BRAKING` retirés (fait le 2026-12-28 ; `test_combus_loopback` prend `FAILSAFE_SOFT` comme canal `SYSTEM` numérique d'exemple ; `LightPinCfg` et `LightPort` retirés de `machines_struct.h` ; la bibliothèque `lib/statusLED`, qui ne servait qu'à l'ancien module, retirée aussi, propriétaire) ;
8. **la preuve** : une suite Unity `test_light`, des mutants ; le drapeau « feux présents » attend l'étape (e). **Revu le 2026-12-28** (propriétaire) : pas un simple drapeau « présent », mais **un enable du module, comme la broche enable d'un circuit, et un état en retour** : une commande qui active ou coupe le module de feux d'une carte, et l'état publié qui confirme qu'il est actif (sa table acceptée au boot). À définir, puis à coder.

   **Architecture validée le 2026-12-29** (propriétaire : l'agrégation se fait dans le module, pas dans une chaîne ; un module ne lit qu'un canal et n'en publie qu'un) :
   - **deux canaux par nœud, pas un par bus de feux** : la santé est celle du module, pas de chaque feu. Les deux en `SYSTEM` numérique : la carte son et lumière est externe, en UART, les deux canaux passent le lien entre cartes. Noms proposés : `LIGHT_OFF` (la commande) et `LIGHT_FAULT` (l'état). Pas de suffixe `_SAFE`, pour ne pas les confondre avec le failsafe ;
   - **la commande, `LIGHT_OFF` : le module lit un canal, sans chaîne**. Sur le Volvo, la seule raison de couper est un switch « mute » (propriétaire) : le mapper le pose directement sur `LIGHT_OFF`. Polarité « couper » plutôt qu'« activer » : un bus neuf, à 0, laisse les feux actifs ;
   - **l'état, `LIGHT_FAULT` : écrit par le module lui-même**, à chaque boucle, d'après sa **santé** : son init réussie, sa table acceptée, ses devices et ses fournisseurs de ports inscrits. Pas de chaîne non plus ;
   - **coupé n'est pas un défaut** : un module coupé par `LIGHT_OFF` reste sain, `LIGHT_FAULT` reste à 0. La commande dit « ce qu'on lui demande », l'état « ce qu'il peut faire » ;
   - **la règle anti-oscillation** (propriétaire : les clignotants feraient osciller l'état) : **l'état ne lit jamais les sorties ni les canaux de rythme** (le niveau d'une lampe, un canal de clignotant), seulement la santé du module. Cette règle sera écrite aussi à côté du code ;
   - **la carte absente est déjà couverte** : un lien entre cartes perdu lève `BOARD_LINK_FAIL`, dans le failsafe dur ; `LIGHT_FAULT` ne le redétecte pas. Condition : la carte son et lumière envoie vers la carte principale (un lien `TX_RX`), sinon rien ne se surveille ;
   - **la réaction appartient à la machine**, comme pour le failsafe : elle peut prendre `LIGHT_FAULT` comme contributeur de `FAILSAFE_SOFT`, l'afficher sur la télécommande, ou l'ignorer. Le module ne fait que le publier ;
   - **plus tard, si le cas vient** : une deuxième raison de couper, ou une deuxième carte de feux, ajoutent une chaîne devant (les raisons, en OR) ou derrière (les états des cartes) ; le module ne change pas. Écarté pour l'instant : une chaîne en OR à la manière du failsafe (le garde de `cb_or` remet son canal à 1 après lecture, un homme-mort, faux pour une commande et pour un canal reçu par un lien, qui battrait entre deux trames).

   **Les drapeaux renommés le 2026-12-29** (propriétaire : ça doit sentir le runlevel, un manager et des modules clients) : `HAS_LIGHT_COMMANDS` devient **`HAS_LIGHT_MANAGER`** (un seul par machine, comme `HAS_RUNLEVEL_MANAGER` : les chaînes des commandes et le clignotant, seul générateur du rythme), `HAS_LIGHT_RENDER` devient **`HAS_LIGHT_MODULE`** (autant de cartes qu'on veut : chacune rend ses lampes). Les noms ci-dessous sont les nouveaux.

   **Codé le 2026-12-29** :
   - [light_state.cb](../src/core/system/modules/light/light_state.cb) : `LIGHT_OFF` (`SYSTEM` uplink, sous `HAS_LIGHT_MANAGER`, la carte des commandes l'écrit) et `LIGHT_FAULT` (`SYSTEM` uplink, sous `HAS_LIGHT_MODULE`, la carte des lampes l'écrit) ;
   - le rendu : `LIGHT_OFF` éteint tous les rôles, à tout niveau (les lampes par leur effet, les gyrophares ramenés à éteint) ; `LIGHT_FAULT` écrit à chaque boucle, même sans table, à 1 pour une table refusée au boot (la mémoire des états comprise) ;
   - **écart avec la proposition** : la santé ne couvre pas encore les devices ni les fournisseurs de ports. Les devices des lampes sont vérifiés au boot par `hw` (`dc_dev_problem()`), qui ne connaît pas les feux ; les relier demanderait au rendu de connaître le device de chaque lampe. À reprendre si le besoin vient ;
   - **valeur de départ de `LIGHT_FAULT` : 0**, pas 1 : le builder réserve une valeur sûre à 1 aux alarmes du failsafe (`value: fault`, règle validée le 2026-10-27). Sans effet en pratique : le rendu l'écrit dès sa première boucle ;
   - `test_light` prend `HAS_LIGHT_MANAGER` (l'écrivain de `LIGHT_OFF`, que la suite joue à la main) ; 3 tests ;
   - **pas d'écrivain de `LIGHT_OFF` sur le Volvo pour l'instant** (propriétaire, 2026-12-29) : le canal reste à 0, les feux actifs. Le switch « mute » viendra plus tard (un geste de la source et une chaîne de bascule).

   **Revu le 2026-12-29, les portées** (la remorque : un autre nœud, qui n'aurait jamais reçu un `LIGHT_OFF` en `SYSTEM`) :
   - **`LIGHT_OFF` passe en `BASE`** (propriétaire) : c'est une commande, comme `LIGHTS_BUS`, et `BASE` est la seule portée qui passe d'un nœud à l'autre ; une remorque s'éteint avec son camion. Un modèle du catalogue ([light.cb](../src/core/config/combus/channels/light.cb)), sans `requires` ;
   - **dans un pack à lui, `light_core`** ([light_core.cbset](../src/core/config/combus/sets/light_core.cbset)), pas dans `light_13pin` (propriétaire : générique, pas lié à une norme de prise). **Règle : tout type qui a des feux prend `light_core`, tout coupler qui porte des feux le porte aussi.** Un type qui l'oublie ne compile pas (une erreur au build, jamais un oubli muet). Écarté : une injection « core » du builder dans toutes les machines (une règle neuve, contre le principe du catalogue où rien n'entre sans être choisi ; et un type sans feux n'en a pas besoin, un type qui gagne des feux change son empreinte de toute façon). Écrit pour les configs de machine à venir : README des familles, `cb_syntax.md`, README du module ;
   - **`LIGHT_FAULT` passe en `both_or`** : plusieurs cartes à lampes dans un nœud sont plusieurs écrivains (en `uplink`, le builder refuserait). Chacune écrit sa part, le canal lit le OR. Il reste en `SYSTEM` : un état remonte, `BASE` ne fait que descendre ; une remorque a le sien ;
   - **le switch virtuel** (propriétaire) : `LIGHT_OFF` pourra aussi sortir sur un switch matériel, la broche EN d'un circuit, par un device on/off qui lit le canal (`digitalChannel`, `polInv` pour un EN actif bas, `kHwAlwaysPolicy` comme `POWER_SW`). Noté dans le .cb et le README, pour ne pas dériver vers une solution incompatible ;
   - **l'empreinte `BASE` du dumper change** : télécommande et camion à reflasher ensemble ;
   - `test_light` ne prend plus `HAS_LIGHT_MANAGER` : `LIGHT_OFF` vient du type ;
   - **les couplers portent les packs** (vérifié le 2026-12-29) : un coupler prend `- set: <pack>` dans son `base:`, et un nœud qui le déclare reçoit tous ses canaux par injection, même ceux que son type ne choisit pas. Un futur coupler camion → remorque prendra `light_core`, `light_13pin` et `light_truck` (le commentaire de `light_truck` disait « jamais sur un lien » : corrigé) ;
   - **fait le 2026-12-29** (`940e212` le builder, puis le module) : le point ci-dessous. `combus_access.h` gagne les lectures facultatives (`combus_get_digital()` et sa surcharge `std::optional`, `combus_get_analog()` facultatif : absent, faux ou 0). Le rendu lit ses rôles, `BRAKE_BUS`, `DIRECTION_BUS` et `BEACON_MODE` par `combus::opt::` ; `LIGHT_OFF` et `RUNLEVEL` en direct. Preuve : un test des lectures (un modèle de test absent du dumper, un canal présent), 4 mutants qui mordent. Limite : aucun type réel ne manque encore d'un canal de rôle, le cas d'un rôle sans canal n'est prouvé que par le mutant (un rôle lu sur un canal absent reste éteint) ; le premier type sans `light_truck` le prouvera en vrai ;
   - **le point, validé par le propriétaire** : le module lisait tous les canaux de rôle sans condition, donc un type sans `light_truck` (un sous-marin) ne compilerait pas avec `HAS_LIGHT_MODULE`. Le builder générera `combus_opt.h`, un identifiant facultatif par modèle du catalogue (`combus::opt::BEACON_BUS` : l'ID, ou `std::nullopt` quand le type ne l'a pas), chaque ligne avec sa provenance (le type, un pack, un coupler), les absents groupés, les modèles de test identifiés comme tels, une ligne dans le log du build. Le module lira ses rôles par `combus::opt::` : un rôle sans canal reste éteint, sans un `#if`. `LIGHT_OFF` reste lu en direct (le contrat : sans `light_core`, une erreur au build). Le code C reste franc et lisible sans le builder : le builder ne génère que la liste, jamais de logique.
9. **le branchement des fournisseurs de ports** (propriétaire, 2026-12-28 : si les deux cartes fusionnent en une seule, les PWM de l'ESP32 ne suffiront pas, il faudra un expandeur type PCA9685) ; **le code seul, la mise au point plus tard** :
   - `DriverPort` dit d'où il vient : `source` (`NATIVE` par défaut, ou `EXPANDER`) et l'index de l'expandeur ; ses numéros de broches sont alors des canaux de l'expandeur ;
   - un expandeur **s'enregistre au boot comme module optionnel** : une table de fournisseurs de ports (un nom, ses verbes : démarrer, écrire un rapport cyclique sur un canal) ; aucun n'existe encore ;
   - **le routage** : un device sur un port d'expandeur passe par les verbes de son fournisseur, jamais par DcMotorCore ni PwmBroker (les PWM de l'ESP32 ne sont pas consommés) ;
   - **au boot**, `dc_dev_problem()` signale un device dont le fournisseur n'est pas enregistré ;
   - les feux n'en savent rien : une lampe désigne son canal, son `DcDevice` son port ;
   - la preuve : un faux fournisseur dans `test_hw_update`.
   Le §2 avait écarté les expandeurs passifs du concept ; ils reviennent ici comme fournisseurs de ports de la carte, pas comme cas C du module de feux.

   **Fait le 2026-12-28** (l'expandeur visé : le PCA9685, 16 canaux PWM de 12 bits en I2C, une fréquence commune) :
   - **une structure dédiée, `PortExpander`** (propriétaire : pas deux champs à plat dans `DriverPort`, à répéter dans chaque famille de ports), en tête de `port_provider.h` : le fournisseur et le canal. Un port la porte en champ optionnel, `std::optional<PortExpander> expander` : absent, le port est sur les broches de l'ESP32. La même structure servira `ServoPort` et les autres. Elle grandira avec les réglages propres à un canal ; les réglages de la puce (adresse I2C, fréquence commune) restent dans le module de l'expandeur ;
   - le registre ([port_provider.h](../src/core/system/hw/port_provider.h)) : 4 fournisseurs au plus, un nom et **un seul verbe, écrire un niveau sur un canal**. Écart avec le design ci-dessus : pas de verbe « démarrer ». Le module de l'expandeur démarre sa puce lui-même et ne s'inscrit que s'il y arrive. Un expandeur qui ne démarre pas n'est pas inscrit, et le boot le signale : pas de question d'ordre au boot ;
   - **le routage dans `dc_backend`**, la couche testable (pas dans `drv_dev`) : un device sur un expandeur est arrêté (niveau 0) à l'entrée de chaque mode, puis reçoit son niveau par son fournisseur ; un on/off `polInv` est inversé. `dcDriverInit` le saute : ni broche réclamée, ni DcMotorCore ;
   - **au boot**, `dc_dev_problem()` refuse sur un expandeur : un signal autre que `PWM_ONE_WAY` ou `ON_OFF`, un fournisseur non inscrit ;
   - la preuve : un faux fournisseur dans `test_hw_update` (5 tests).
   **Reste ouvert** : deux devices sur le même canal d'un expandeur ne sont pas détectés (le registre des broches ne couvre que l'ESP32). À traiter avec le premier vrai expandeur. Les fournisseurs devront s'inscrire dans `hw_init()`, avant la vérification des drivers.

**L'ordre de l'étape (d)** : le nettoyage (fait, `891ec71`), `BEACON_MODE`, le rendu (`light_update()`, les `LightDev`), `test_light` et ses mutants, les fournisseurs de ports, le gyrophare externe.

**L'étape (d) close le 2026-12-29**, côté logiciel : tout le point 1 à 9 est fait, avec l'enable et l'état du module (point 8), le contrôle de timing des liens et `combus_opt.h`. La doc anglaise est écrite : le rendu (la table des `LightDev`, l'exemple du feu arrière, les effets, les gyrophares externes) dans le [README du module](../src/core/system/modules/light/README.md), les devices, la capacité des ports et les fournisseurs de ports dans le [README du hardware](../src/core/system/hw/README.md). **Doc non relue par le propriétaire** (2026-12-29, « je relirai ça plus tard au calme », mergée sans relecture) : le README du module (les sections « The Render », « The Enable and the State », manager et modules, `light_core`, `combus::opt`), le README du hardware (« Devices and Their Ports »), la section `combus_opt.h` du README du builder, les ajouts de `cb_syntax.md` et du README des familles ; à relire. **Reportés, à reprendre avec le matériel** : le device servo du gyrophare externe (la pile des servos n'est pas dans `hw_update`) et son geste de changement de mode ; la mesure des impulsions du gyrophare (`bench_beacon`) ; deux devices sur un même canal d'un expandeur ; la mesure de la gigue des liens (option 2) ; `PATCH_MOTORS_FORCE_SLEEP`, à retirer une fois `hw_update` prouvé sur le camion. **Suivant : l'étape (e), revue le 2026-12-29** (propriétaire) : **la fin sur une PCA9685**, un module PWM externe en I2C (16 canaux de 12 bits, une fréquence commune), commandé le 2026-12-29. Le premier vrai fournisseur de ports : un module optionnel qui démarre la puce et s'inscrit (`port_provider.h`), des lampes branchées dessus par `PortExpander`. Le reste de la librairie s'y essaie : le rendu, les effets, l'enable et l'état, le gyrophare externe et ses impulsions (`bench_beacon`) s'il s'y branche, deux devices sur un même canal (le point ouvert du point 9). Puis un second merge, le tag de test de (e) et l'archive du chantier. **La carte auxiliaire son et lumière sort du chantier** : elle devient l'épreuve de la norme matérielle (WIP Master §2, ordre 5 ; [archive Hardware ports](<archives/2027-01 - Hardware ports.md>)), définie par IA à partir de son schéma ; les essais réels des feux sur elle viendront avec elle.

**La forme d'une ligne de `LightDev`** (validée le 2026-12-28, propriétaire : « à bien formaliser dans la doc en fin de rework ») : une ligne par lampe physique (une sortie) ; un nom ; ses rôles, chacun avec son niveau (le feu arrière gauche : position 30 %, stop 100 %, clignotant gauche 100 %) ; un effet pour toute la lampe (aucun, fondu, xénon) et la durée du fondu ; son canal de sortie. À chaque boucle, le rendu prend le plus fort des rôles allumés et l'écrit sur le canal ; le `DcDevice` de la LED lit ce canal, comme pour un moteur : le rendu ne connaît jamais la broche. Une lampe qui sert un clignotant ne fond jamais. La table vit dans la config de la carte, à côté de `dcDev` ; une carte sans table n'allume rien. **À la clôture** : cette explication, avec l'exemple du feu arrière, passe dans le README du module.

**Gardé en idée** (2026-12-28) : un bloc générique du cœur, un « sélecteur à crans » (un bouton fait défiler éteint, 1 … N), que le gyrophare et les feux de travail partageraient. Écarté pour l'instant (propriétaire) : avec le run level dedans, il devient trop spécialisé. À reprendre si le cas revient dans d'autres modules.

Déplacé à l'étape (d) : **la table des `LightDev`** et leur liaison au boot. Sans le module de feux qui la lit, elle ne ferait rien et ne se testerait que contre elle-même. Retiré de (a) : **le klaxon**, immatériel sur le Volvo (du son seulement) : il relève du module son (WIP Master §3 bis, `SigDevice`).

## 3 decies. Les packs de canaux (décidé le 2026-12-27, l'étape (b))

**Un pack** est un groupe de modèles du catalogue `BASE`, pris ou laissé en entier : il ne redéfinit aucun champ, il ne fait que regrouper. Un pack par fichier, `src/core/config/combus/sets/<nom>.cbset` : le nom du fichier est l'identifiant du pack (comme le dossier d'un coupler), en minuscules pour ne jamais le confondre avec un canal. Une liste plate (pas de pack dans un pack). Style bloc, un champ par ligne, comme les `.cbchain`.

```yaml
# light_13pin.cbset — the base of the lights: the 13-pin plug (ISO 11446), the minimal
# compatibility, shared by a vehicle, a coupler and a trailer, always whole

infoName: "Lights, 13-pin base"
nodeDirection: uplink                  # on a coupler: from the towing vehicle to the trailer
channels:
  - LIGHTS_BUS                         # position lights
  - INDICATOR_LEFT_BUS                 # the rhythm of the flasher, made on the main board
  - INDICATOR_RIGHT_BUS
  - HAZARDS_BUS
  - FOG_REAR_BUS                       # a new model
  - BRAKE_BUS                          # each light module derives the stop from it
  - DIRECTION_BUS                      # ... and the reverse light
```

**Trois sortes de packs** (propriétaire) :

| Pack | Qui le porte | Sur le lien d'attelage |
|---|---|---|
| `light_13pin`, la base | tous : un véhicule, un coupler, une remorque | toujours, en canaux stables |
| un pack privé d'une famille de véhicules, `light_truck` (feux de croisement et de route, gyrophare, feux de travail, cabine) | les camions | non : il reste dans le véhicule |
| un pack remorque, plus tard (la ridelle arrière actionnable…) | les remorques et le coupler qui les attelle | oui, en option : un candidat du lien |

Les packs se rangent **par thème**, pas tous dans les feux : la ridelle est un actionneur. Le nom d'un pack privé dit sa famille (`light_truck`, plus tard `light_excavator`…).

**Reprendre un pack** : `- set: <nom>` dans la section `base:` d'un `.mtype` ou d'un `.coupler` ; le builder le déplie à cet endroit. Sur un coupler, son `nodeDirection` par défaut est celui du pack (le sens fixé par la norme), un choix peut le préciser ; une option est un candidat du lien (`candidate: true`).

**L'ordre des canaux** (le MD5 et la trame en dépendent) :
1. le contrat d'un lien vient du seul `.coupler` : les deux bouts lisent le même fichier, dans le même ordre ; un nœud n'ajoute jamais de pack au lien de lui-même, ses packs privés restent dans son `BASE` ;
2. dans un pack, l'ordre de sa définition ;
3. dans un contrat, l'ordre des choix, chaque pack déplié à sa place ;
4. un modèle déjà présent (cité directement, ou venu d'un pack plus haut) garde sa première place : un modèle cité directement et par un pack est **un seul canal** (`BRAKE_BUS` et `DIRECTION_BUS` sont aussi des bus de la traction) ;
5. les candidats passent après les stables (la règle du lien) : les packs d'options se rangent en fin de trame, et la base reste lisible par une remorque sans option.
Écarté : trier les canaux par nom (le MD5 ne dépendrait plus de l'écriture, mais la trame deviendrait illisible et un pack serait dispersé).

**Refusé par le builder** : un pack inconnu, un modèle inconnu dans un pack, le même pack deux fois dans un contrat, un fichier qui définit plus d'un pack, un `nodeDirection` manquant sur un coupler quand le pack n'a pas de défaut.

**Les nouveaux modèles** (numériques, valeur sûre `low`) : `FOG_REAR_BUS`, `LOW_BEAM_BUS`, `HIGH_BEAM_BUS`, `BEACON_BUS`, `WORK_LIGHTS_BUS`, `CAB_LIGHT_BUS`. Les MD5 du `BASE` du dumper changent. **`BRAKING`** (`BRAKE_BUS` et `DIRECTION_BUS` suffisent) **est retiré à l'étape (d)**, pas en (b) : il sert encore d'exemple de canal `SYSTEM` numérique à la suite `test_combus_loopback` et au tableau de bord de la simulation ; il partira avec l'ancien module de feux, son seul vrai lecteur.

## 4. Règles déjà validées, et ce qui reste à revoir

Validées pendant le link rework (2026-10-27), toujours justes :
- **R2. Les feux ne lisent jamais un contributeur du failsafe** (`VBAT_FAIL`) : seulement les agrégats `FAILSAFE_HARD`, `FAILSAFE_SOFT`, ou le run level. Raison : un contributeur est remis à vrai après chaque lecture (preuve de vie) ; les warnings clignoteraient en permanence.
- **R3. Une valeur hors de l'énumération du run level** (négative, ou ≥ `COUNT`) prend la case la plus sûre.

Abandonnée (question 5, 2026-12-26) :
- **R1** disait « en `HALT`, les warnings clignotent, comme sur un véhicule en panne ». `HALT` est devenu **`SHUTDOWN`, l'extinction du nœud** (2026-12-18), et un clignotement y serait trompeur : en `SHUTDOWN`, tout s'éteint ; les warnings vont à la faute douce (§3 septies).

Les canaux existants (état du 2026-10-27, **revu le 2026-12-29**) : les canaux du catalogue sont maintenant écrits par les chaînes du manager (étape (c)) et rangés en packs (`light_core`, `light_13pin`, `light_truck`) ; `BRAKING` est retiré (étape (d), point 7) : le stop et le recul se tirent de `BRAKE_BUS` et `DIRECTION_BUS`.

Le « Light module v2 » de [deferred_features.md](deferred_features.md) §5 (une table de descripteurs par LED, un masque de run level par LED) date d'avant les chaînes, les blocs et les modules : l'idée de la table reste, sa forme sera celle du module.

---

## Annexe A. L'ancien module (avril 2026) : la liste de ce qu'il savait faire

À lire comme une liste de besoins, pas comme du code à reprendre. Environ 1 800 lignes, dans `src/core/system/light/` et `src/core/config/machines/dumper_truck/light/` :
- **deux couches** : une table de masques par run level (`kRunLevelMask`) et un masque calculé depuis le bus à chaque cycle (`light_interpreter.cpp`) ; un canal s'allume si l'un des deux le demande ;
- **les types de feux** (`light_core.cpp`) : feu simple PWM avec effet xénon, clignotant avec feu de position latéral, feu arrière (position et stop), gyrophare, atténuation pendant le démarrage ; tout s'éteint quand le masque du run level vaut 0 ;
- **la sortie matérielle** : `light_init()` réserve les sorties PWM d'après la config de la carte (`LightPort`) ; un gyrophare à servo (`light_servo_beacon`) ;
- **une barre néopixel** : cinq animations reprises du projet d'origine ;
- **la config d'un dumper** : `dumper_truck_lights.h` (les canaux de LED, les clignotants, le néopixel, la table par run level).

Il ne tournait pas : rien ne l'appelait, rien ne le compilait (aucun env ne définit `LIGHT_ENABLE`), et il lisait trois canaux disparus (`LOW_BEAM`, `HIGH_BEAM`, `ROOF_LIGHT`). Ses défauts de fond : les warnings permanents (lecture de `VBAT_FAIL`, d'où R2), tout éteint en `HALT` (d'où R1), une lecture hors du tableau des run levels (d'où R3), un `hazardsWhile5thWheelOpen` jamais fini, des lectures directes du bus au lieu des accesseurs.

<!-- EOF WIP - Light rework.md -->
