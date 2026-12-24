# WIP - Traction

Cahier des charges de la **traction simulée** du dumper : l'inertie, la boîte, le régime, les sous-vitesses et le régulateur, écrits dans la pile des chaînes ([chaînes en détail](../src/core/system/combus/processors/chains.md)). Ouvert le 2026-12-11 ; repris le 2026-12-19 sur la branche `traction-rework`, pour tout faire d'un bloc (décision du propriétaire : pas de demi-travail), en gardant **la perspective du son** tout au long : le module son n'existe pas encore, Claude joue son interprète.
Public : le propriétaire, qui corrige les valeurs sur le camion, et les sessions de travail.

---

## 1. Les chaînes de la dumper

Une chaîne par sous-système. Le **corps** tourne à tous les niveaux (le `minimal`) ; `processing` et `simulation` au niveau `sim` seulement. Les blocs sont ceux du module traction du cœur (`core/system/modules/traction/`) ; la dumper en donne des copies réglées dans ses `chains/`, et garde `sim_switch` dans ses `blocks/`.

| Chaîne | `in` → `out` | Corps (tous niveaux) | `sim` |
|---|---|---|---|
| `traction` | `THROTTLE_STICK` → `TRACTION_BUS` | le stick signé ; son signe sur `DIRECTION_BUS` | `simulation` : bloc `traction_update` (inertie, effort du moteur, frein moteur, régulateur, sous-vitesses) |
| `brake` | `BRAKE_STICK` → `BRAKE_BUS` | la pédale (`abs`, `scale`) | `processing` : bloc `cb_rev_stick_brake_update` (le frein d'inversion) |
| `engine` | `THROTTLE_STICK` → `ENGINE_RPM_BUS` | le régime et la charge suivent le stick, sans inertie | `simulation` : bloc `engine_update` (la boîte, le régime, la charge) |
| `cruise` | `CRUISE_CTRL` → `CRUISE_CTRL` | `body: none` | `simulation` : bloc `cruise_update` |
| `subgear` | `GEAR_SUB_CTRL` → `GEAR_SUB_CTRL` | `body: none` | `simulation` : bloc `subgear_update` |
| `sim_switch` | `DIRECT_DRIVE_BTN` → `SIM_ENABLE_CTRL` | la bascule, prise seulement à zéro | — |

`gear.cbchain` et le bloc deux vitesses (`cb_two_speed_update`) ne servent plus à la dumper : `GEAR_BUS` est écrit par la chaîne `engine`. Le bloc a été retiré du cœur avec ses tests le 2026-12-22 (l'audit des processeurs : plus aucune chaîne ne s'en servait).

Les chaînes se lisent par l'instantané : la traction lit le rapport et le régime de la boucle d'avant, le moteur lit la vitesse des roues de la boucle d'avant. Une boucle de 20 ms par maillon, imperceptible.

## 2. Le contrat avec le son

Ce que la machine publie pour le son, et ce qu'il en fait. Rien n'est propre au son : le tableau de bord et la télémétrie lisent les mêmes bus.

| Bus | Ce qu'il dit | Ce que le son en fait |
|---|---|---|
| `ENGINE_RPM_BUS` | le régime, **en tr/min**, jamais sous le ralenti (700) | la hauteur du moteur ; le profil son fait la correspondance avec ses échantillons |
| `ENGINE_LOAD_BUS` | **nouveau** : la part du moteur qui travaille, 0 à `CbusMaxVal` (la demande quand les roues prennent de la vitesse, une part à vitesse tenue, 0 en roue libre, au frein et pendant un passage) | le volume, le cognement (knock), le turbo et la soupape à la relâche ; régime haut et charge nulle : le frein moteur (jake brake) |
| `GEAR_BUS` | le rapport engagé, 1 à 6 ; **0 pendant un passage** (l'embrayage ouvert, l'effort coupé) | le passage : le changement de rapport, le creux de charge, la chute du régime |
| `TRACTION_BUS`, `DIRECTION_BUS` | la vitesse des roues, le sens | le bruit de roulement, le bip de recul |
| `BRAKE_BUS` | le frein | le souffle de l'air à la relâche |
| `RUNLEVEL` | le niveau | le démarreur (`STARTING`), l'arrêt (`TURNING_OFF`), le moteur tourne (`RUNNING`) |

- **Au niveau `minimal`**, le moteur reste vivant : le corps de la chaîne `engine` donne au régime et à la charge la taille du stick, sans inertie.
- **Un réglage « son » de la télécommande** (coupé, ou en plusieurs crans) viendra avec le module son : c'est son affaire, la machine n'a rien à changer.
- Pas de bus « passage en cours » : le rapport à 0, la charge à 0 et le régime qui tombe le disent déjà.

## 3. L'effort du moteur et la boîte

Les chiffres sont ceux de la Volvo A60H (sources : fiches Volvo CE et Allison, recherche du 2026-12-19) : un moteur **Volvo D16** (régime nominal vers 1800 à 1900 tr/min, couple maximal vers 1100 à 1200, régulateur à 2100) et une boîte **Allison 6630 ORS**, 6 rapports avant, convertisseur de couple de 1,85, **55 km/h en 6e**. Les rapports exacts de la 6630 n'ont pas été trouvés : on garde ceux du preset de l'ancienne simulation, cohérents avec cette famille (4,00 / 2,68 / 2,01 / 1,35 / 1,00 / 0,67).

**Le régime** (`drivetrain.h`) : la vitesse des roues divisée par la part du rapport (la 6e à la vitesse max = 1900 tr/min). Chaque rapport a sa fenêtre : au-dessous du seuil bas le moteur peine, au-dessus du haut il s'emballe.

**L'effort** (`traction_update`) : le pas d'accélération des roues =
- `accelStep` (la traction de la 6e au couple maximal),
- × le rapport (la 1re tire environ six fois plus que la 6e : le punch des petites vitesses, l'allonge des grandes),
- × le couple au régime courant (la courbe du D16 : 60 % au ralenti, 100 % de 1150 à 1400, 85 % à 1800, rien au régulateur),
- × le convertisseur à basse vitesse (1,85 au calage, jusqu'au couplage de la 1re),
- × la part de la demande (jamais moins d'un quart),
- × l'effort d'une sous-vitesse,
- ÷ la masse (`massPct`).
Pendant un passage (rapport 0), aucun effort : la machine roule sur son élan. Le frein moteur ajoute à la roue libre, plein en 1re, rien en 6e (`engineBrakePermil`).

**La boîte** (`engine_update`) : parmi les rapports jouables (le régime dans sa fenêtre), la **politique** choisit (`policyPermil` : 0 le plus bas, la traction ; 1000 le plus haut, l'économie ; 500 par défaut). Le stick à 90 % ou plus (kick-down) prend le plus bas. On monte **un rapport à la fois**, on descend **droit au rapport voulu** ; après un passage, pas de nouveau choix de la politique pendant `guardMs` (1,5 s) : c'est ce qui empêche l'oscillation de l'ancienne boîte. Un moteur qui s'emballe ou qui peine passe tout de suite. À l'arrêt : la 1re, sans passage. **En arrière, deux rapports à eux** (`kReverses`, choisis par le signe de la vitesse) : R1 a le rapport de la 2e, R2 celui de la 4e, et R2 plafonne au régulateur vers **55 % de la vitesse max** (décision du 2026-12-20). Essais du même jour : d'abord six rapports en arrière, puis deux rapports plafonnés à 27 %. Sur un modèle RC, le plafond de vitesse est aussi celui de la commande du moteur : à 27 %, le camion ne montait pas un talus en arrière. R1 n'a pas le rapport de la 1re, car le saut vers R2 aurait laissé le moteur sous le ralenti après le passage (590 tr/min).

**La boîte à la main** (décisions du 2026-12-21) : un **levier qui décide, protégé**, façon Tiptronic ou mode manuel d'une Allison. L'« influenceuse » (une boîte auto qu'on pousse) a été écartée : son effet se sent mal, son garde la ramène vite, et le kick-down couvre déjà le « plus de couple en côte ».
- Sur la route, DROITE ou GAUCHE (`GEAR_UP_BTN`, `GEAR_DOWN_BTN`) passe en manuel et demande le rapport voisin. Il est **refusé si son régime sort des limites du moteur à la main**, de 1000 à 2000 tr/min (`kHandMinRpm`, `kHandMaxRpm`) ; un appui refusé passe quand même en manuel, sur le rapport engagé. Jamais pendant un passage.
- En manuel, la boîte **tient le rapport demandé**, jamais la politique. La **protection ne joue qu'aux extrêmes** : au-delà du régulateur (2100) un rapport au-dessus, sous 800 tr/min (`kHandLabourRpm`) un rapport en dessous, et le rapport demandé suit. Entre les deux, le rapport est tenu ; stick à fond, le moteur plafonne au régulateur dans ce rapport.
- **Essai du 2026-12-21 qui a corrigé ça** : la première version acceptait et protégeait le manuel avec les fenêtres de la politique de l'automatique. Ces fenêtres sont étroites et presque disjointes (à 50 %, la 4e serait à 1915 tr/min pour une fenêtre qui finit à 1800, la 6e à 950 pour une qui commence à 1200). Les flèches étaient donc refusées presque partout, et une rétrogradation acceptée aurait été annulée par la protection. Les tests se tenaient à 21 %, une des rares vitesses où deux rapports sont jouables : ils ne l'ont pas vu.
- **Un appui long de 3 s** sur une flèche (`longPressMs`, comme la clé) revient en automatique. L'appui court agit dès l'appui ; l'appui long ajoute son effet au bout de 3 s.
- **Le manuel survit à l'arrêt**, en 1re : la logique d'une boîte mécanique. Ce n'est pas un risque, puisque le manuel ne fait jamais accélérer la machine seul. Piste pour plus tard : une rétrogradation automatique selon le régime en décélération.
- En sous-vitesse, les flèches choisissent la sous-vitesse, pas le rapport.
- `GEAR_CTRL` porte le rapport demandé (0 = automatique), écrit par le bloc moteur : pour le son et l'affichage (« M4 »).

**Le régime suit sa cible avec sa propre inertie** (`rpmRise`, `rpmFall`) : celui du rapport (le nouveau pendant un passage), relevé par le convertisseur avec la demande jusqu'au calage (1600 tr/min, stick à fond, roues tenues).

**Plus tard** : la télémétrie (charge du camion, pente) entrera au même endroit que la masse, sans rien changer à la boîte.

**Idée du propriétaire (2026-12-20), pour plus tard** : un attelage (remorque, semi) qui alourdit le camion à la volée une fois attelé. Même point d'entrée : un facteur de masse lu en direct au lieu du `massPct` figé. À penser avec le contrat `BASE` et les liens entre nœuds (qui dit « attelé », et avec quel poids).

## 4. Les sous-vitesses et le régulateur

**Sous-vitesses** (`subgear_update`, `GEAR_SUB_CTRL`) : SHARE allume le mode (la 1re sous-vitesse) ou l'éteint, **seulement à l'arrêt** ; dans le mode, DROITE et GAUCHE (`GEAR_UP_BTN`, `GEAR_DOWN_BTN`) choisissent la sous-vitesse (1 à 3), à tout moment. Elles plafonnent la vitesse (20, 30, 40 % de la vitesse max) et adoucissent l'effort (30, 50, 80 %). **Le stick s'étale sous le plafond** : le stick à fond donne le plafond, à moitié la moitié du plafond ; toute la course du doigt sert au travail lent, comme une machine hydrostatique. Relâcher le stick ralentit, sans frein. Le plafond borne la vitesse, jamais le pied sur la pédale : la demande de la poussée est le stick lui-même, toute sa course (correction du 2026-12-21 ; avant, le stick à fond ne demandait plus que le plafond, et la 1re sous-vitesse ne gardait que 7,5 % de la poussée au lieu de 30 %).

**Le modèle retenu : celui du dumper** (décision du 2026-12-21). Sur un tombereau articulé, le conducteur dose sa vitesse lente à la pédale ; rien ne la tient tout seul. Le modèle du tracteur agricole (rapports très lents et accélérateur à main qui fixe le régime) a été écarté : il demande des commandes que la manette n'a pas de libres. Essai du 2026-12-21 qui l'a décidé : le maintien d'office de la vitesse atteinte ne faisait que monter. En redescendant de sous-vitesse puis en remontant, le camion réaccélérait seul à l'ancienne vitesse ; et il était impossible de ralentir, puisque le stick tiré est le frein d'inversion, qui coupe tout. La boîte continue de travailler normalement (avec les vrais rapports, la 1re seule ne couvre que 18 % de la vitesse : on ne la force plus). Hors `RUNNING`, le mode est éteint au démarrage suivant.

**Régulateur** (`cruise_update`, `CRUISE_CTRL`, la vitesse tenue, signée, 0 = coupé) :
- **à la main, sur CARRÉ seul, sur la route comme en sous-vitesse** (décisions du 2026-12-20 et du 2026-12-21) : un **appui court** prend la vitesse du moment, régulateur coupé ou allumé ; un **appui long de 3 s** coupe (`longPressMs`, comme la clé). L3 n'en fait plus partie (`CRUISE_UPDATE_BTN` retiré) : appuyer sur le stick le faisait bouger, et le régulateur le lisait comme un frein. **Jamais de reprise d'une ancienne consigne** : c'est le même risque que la remontée de sous-vitesse, une machine qui repart seule à une vieille vitesse. HAUT et BAS (`CRUISE_UP_BTN`, `CRUISE_DOWN_BTN`) déplacent la consigne de 2 % de la vitesse max par appui (`stepPermil`, environ 1 km/h) ; régulateur coupé, ils l'allument à la vitesse du moment décalée d'un pas (SET+, SET−). C'est le moyen de ralentir sans le stick, dont la moindre touche en arrière relâche tout. Le stick poussé au-delà va plus vite ; relâché, la machine revient à la vitesse tenue ;
- **en sous-vitesse, la consigne ne dépasse jamais le plafond** : une sous-vitesse plus basse la ramène dessous, une plus haute ne la relève jamais. La machine n'accélère jamais seule ;
- **il relâche, et ne revient jamais seul** : au frein (pédale ou stick tiré), au stick contre son sens, aux roues dans l'autre sens, à l'arrêt, au changement de mode, et dès que la machine n'est plus en `RUNNING`.

**Le frein d'inversion hybride** (décision du 2026-12-19) : la zone de manœuvre est une **vitesse**, plus un rapport. Sous `manoeuvreUpTo` (50 % de la vitesse max), un coup de stick arrière freine puis repart à l'envers sans le neutre ; au-dessus, le neutre est obligatoire. La vitesse qui compte est celle du début du freinage. Le frein ne dépend plus de la boîte.

## 5. Les réglages (valeurs de départ, à corriger sur le camion)

Les valeurs marquées **son** ne se règlent qu'à l'oreille : elles attendent le module son.

| Réglage | Où | Valeur | Son |
|---|---|---|---|
| `accelStep` (6e, couple max) | `traction.cbchain` | 50, le camion à vide (essais du 2026-12-20 : 60 trop vif, 1→2 en 1,1 s ; 20 trop lent à vide, mais juste pour un camion chargé, à garder pour la simulation de charge) | 2026-12-24 : 40 trop lent en manœuvre, essai à 50 |
| `coastStep`, `brakeStep`, `massPct` | `traction.cbchain` | 110, 2185, 100 | 2026-12-24 : 328 et 3277 arrêtaient le camion à la moindre touche de L2 (roue libre 5 s). Roue libre maintenant environ 15 s ; frein à fond environ 0,7 s, pédale ou urgence du stick |
| courbe de la pédale | `brake.cbchain` (dumper) | `cb_expo_fn`, 1000 ‰ | 2026-12-24 : nouveau processor ; quadratique : 10 % de L2 donne 1 % du frein, la moitié un quart, le bout tout le frein (700 ‰ n'était pas assez progressif). L'inversion du stick reste linéaire. Si ça ne suffit pas : une courbe cubique (`power: 3`) |
| `engineBrakePermil` | `traction.cbchain` | 250, la roue libre augmentée d'un quart en 1re (essais du 2026-12-20 : 1000 puis 500 trop forts) | oui |
| `policyPermil`, `guardMs` | `EngineCfg` | 500, 1500 ms | |
| `shiftUpMs`, `shiftDownMs` (le creux) | `EngineCfg` | 400, 250 ms | oui |
| `rpmRise`, `rpmFall` (l'inertie du régime, tous les 20 ms) | `EngineCfg` | 60, 40 tr/min | oui |
| `holdLoadPermil` (la charge à vitesse tenue) | `EngineCfg` | 300 | oui |
| `manoeuvreUpTo` | `CbRevStickBrakeCfg` | 50 % de la vitesse max | |
| `longPressMs` (l'appui long : CARRÉ, les flèches) | `CruiseCfg`, `EngineCfg` | 3000 ms, comme la clé | |
| `stepPermil` (le pas de HAUT et BAS) | `CruiseCfg` | 20 ‰, environ 1 km/h | |
| `emergencyAt` | `CbRevStickBrakeCfg` | 90 % du stick | |
| sous-vitesses (plafond, effort) | `config/drivetrain/drivetrains.cpp` | 20/30/40 %, 30/50/80 % | 2026-12-24 : la 3e à 60 % était trop rapide sur le camion ; la 3e prend la vitesse de l'ancienne 2e |

## 6. À essayer, et ce qui reste ouvert

- **Sur le camion, roues levées** : l'accélération par rapport (le punch du départ, l'allonge en 6e), les passages et leur creux, la politique et la stabilité de la boîte (pas d'oscillation), le frein moteur, les sous-vitesses, le régulateur et tous ses relâchements, le frein hybride à la vitesse de manœuvre.
- **Le régulateur et la clé : une veille automatique, voulue** (décision du 2026-12-21). Le délai d'inactivité de la clé (2 min, `idleTimeoutMs`) compte en `RUNNING` tant que toutes les entrées sont au repos (`INPUTS_SAFE_INIT`), régulateur ou pas. Toutes les entrées de la dumper comptent, sauf la clé (`safeAtInit: false`) : direction, benne, klaxon, CARRÉ, les flèches. La moindre correction de trajectoire relance le délai. C'est le principe de la veille automatique des trains (la VACMA) : le conducteur montre de temps en temps qu'il est là, sinon la machine s'arrête. Un camion RC régulé qui roule 2 min sans une correction de direction est rare ; s'il arrive, un coup de direction ou de klaxon suffit.
  - **Écarté** : un canal « la machine travaille » lu par la clé (le 2026-12-20 puis 2026-12-21 : un canal pour un seul cas, et un risque d'incohérence avec `RUNLEVEL`, une machine en `IDLE` qui « travaille ») ; une config vivante de la clé (elle devrait lire le régulateur quand même, et un front de sortie raté laisserait le délai coupé) ; un délai allongé pour la Volvo (ça repousse sans régler).
  - **Pistes si le besoin se fait sentir** : une alerte avant la coupure (un bip du module son quelques secondes avant, un lecteur de plus, sans nouvel auteur) ; une micro-accélération ou décélération, imperceptible, qui relance le délai. À savoir avant de la creuser : le délai ne lit que les entrées ; une variation produite par le régulateur lui-même ne les touche pas et ne relance rien telle quelle, et une variation du stick sous sa bande de repos ne compte pas non plus.
- **Les MD5 du `BASE` changent** (`ENGINE_LOAD_BUS` entre dans le `BASE` du type) : sans effet aujourd'hui, la Volvo est pilotée par sa manette PS4, sans nœud lié ; un futur nœud lié devra être reflashé avec elle.
- **La manette** (2026-12-21) : HAUT et BAS pour la vitesse (`CRUISE_UP_BTN`, `CRUISE_DOWN_BTN`) ; DROITE et GAUCHE pour les rapports (`GEAR_UP_BTN`, `GEAR_DOWN_BTN`) : les sous-vitesses dans leur mode, la boîte à la main sur la route ; CARRÉ pour le régulateur ; L3 libre. La dumper a 9 boutons, le lien de la télécommande aussi : son MD5 change, un futur firmware de télécommande devra être reflashé avec elle.
- **`DRIVE_STATE_BUS` retiré** (2026-12-21) : le channel n'était plus déclaré nulle part, sans auteur ni lecteur. Ses trois bits (`ACTIVE`, `FWD`, `BRAKE`) sont portés à part par `DIRECTION_BUS`, `BRAKE_BUS` et `TRACTION_BUS`. Retirés avec lui : l'encodage (`DriveState`, `DriveStateBus` dans `simulation_struct.h`), le processeur `cb_dir` qui le calculait (utilisé par aucune chaîne) et son test. Les deux champs de l'archive `SimDev` qui le citaient sont partis avec elle le lendemain.
- **L'archive `SimDev` retirée** (2026-12-22) : l'ancienne architecture de simulation (`SimTractionCfg/State`, `SimBrakeCfg/State`, `SimDev`), abandonnée (`deferred_features.md` §1), n'était utilisée nulle part : `sim_traction`, `sim_gear` et `sim_brake` n'existaient déjà plus. Il n'y avait rien à migrer : ce chantier et celui des processors l'ont remplacée par les chaînes et leurs blocs. `include/struct/simulation_struct.h`, devenu un simple relais d'inclusions, est retiré : ses lecteurs incluent `combus_proc_struct.h` directement.
- **La valeur sûre = le zéro logique, codée** (2026-12-22, la fin du WIP Simulation chain, son étape SC5). La règle décidée le 2026-10-29 n'était pas dans le builder : il exigeait encore `CbusNeutral` de tout analogique et avertissait sur sept channels pourtant justes. Maintenant, un channel `zeroAt: neutral` déclare `CbusNeutral`, un `zeroAt: start` déclare 0 (un nombre, `CbusMinVal`, ou une énumération qui vaut 0, comme `RunLevel::IDLE` : le builder lit l'énumération). Tout autre cas est une **erreur** ; la liste vivante disparaît.
  - `GEAR_BUS` passe de 1 à 0 (pas de rapport, pas de poussée ; décision du propriétaire). Au niveau `minimal`, personne ne l'écrit : un lecteur sait par `SIM_ENABLE_CTRL` qu'il n'y a pas de boîte simulée.
  - Les channels centrés le disent : les six axes PS4 et les modèles d'essai des liens (`TEST_BRAKE_BUS`, `TEST_TILT_ANGLE`, `TEST_AXLE_LOAD`) déclarent `zeroAt: neutral`. Tout ce qui les écrit et les recopie le fait en brut : aucune valeur qui circule ne change. Une chaîne de recadrage d'un stick (aucune dans le projet aujourd'hui) le reçoit désormais centré, comme le veut la norme des processors. `TEST_THROTTLE_BUS`, hors des liens, passe à 0 sans `zeroAt: neutral` : les tests des accesseurs ont besoin d'un tel channel. Les MD5 des liens d'essai changent (le banc se recompile d'un bloc).
  - `RUNLEVEL` : son vieux problème (au neutre, −1 donc `HALT`) venait de l'ancienne règle ; avec `IDLE` = 0, il est à son zéro logique.
  - Les dashboards lisent les analogiques par les accesseurs : `combus_get_analog` pour une valeur logique (run level, régime, rapport, ligne `drivetrain`, sens), `combus_get_raw_analog` pour une colonne « raw » ou un pilote qui lit en brut. Les colonnes « Pct » suivent le `zeroAt` du `.cb` (`dashPctLogical`) : un frein relâché s'affichait à −100 %.
  - `steering` et `dump` : la réécriture voulue le 2026-11-23 est faite (entrée `*_STICK`, sortie `*_BUS`, la rampe au niveau `sim`) ; le propriétaire valide leur comportement (2026-12-22).
- **L'audit des processeurs et des accesseurs** (2026-12-22, demandé par le propriétaire avant la clôture). Chaque processeur et chaque bloc relu pour le pipeline logique en `int32_t` et la lecture par les accesseurs :
  - **le moteur des chaînes** passe par les accesseurs (`combus_get_analog`, `combus_set_analog`, et `combus_logical_of` pour l'instantané) : une seule définition de la conversion brut ↔ logique ; son écriture se fait en 64 bits, l'ancien `value += CbusNeutral` en 32 bits pouvait déborder avant d'être borné. Le lanceur des chaînes, `main.cpp` et `input_sources.cpp` lisent aussi le run level par l'accesseur ;
  - **`cb_scale`** : calcul en 64 bits (`65535 × 65535` ne tient pas sur 32), le signe gardé, plus de cast en `uint16_t` (le moteur borne à l'écriture) ; **`cb_bypass`** : `forceValue` en `int32_t` (une valeur logique négative) ; **`cb_runlevel`**, **`cb_btn`** et voisins : casts et comparaisons en `int32_t` ; les commentaires de `cb_ramp`, `cb_abs`, `cb_scale` remis au logique ;
  - **retirés** : `cb_center` (il soustrayait un neutre à la main, faux sur une valeur déjà logique ; aucune chaîne) et `cb_two_speed` (plus aucune chaîne depuis la boîte de ce chantier), avec leurs tests ;
  - **un défaut latent corrigé dans le mappeur des sources** : l'inversion d'un axe faisait `max - v`. Le neutre vaut 32767 et la plage 65535 : un stick inversé au repos sortait à 32768, une unité à côté, et le contrôle « entrées au repos » du démarrage, exact, ne l'aurait jamais vu au repos (démarrage refusé à vie). Un axe centré se retourne maintenant autour de son neutre. Aucune table ne l'inversait encore ;
  - **laissé au chantier des feux** : `light_interpreter.cpp` lit encore en brut, mais aucun env ne le compile (WIP Light rework §3.5).
  - **le code mort retiré** : les huit processeurs archivés en `.cbpro.bak` (`cb_gear`, `gear_fsm`, `cb_brake`, `cb_cruise` : les blocs de ce chantier les remplacent), leur affichage dans le dashboard, les états et la config qu'ils étaient seuls à lire dans `gear_struct.h`, le shim `motion_presets.h`. **Laissé au rework du son** : le profil de boîte de l'ancienne simulation, que seul le profil son lit encore (`deferred_features.md`, SoundDevice).
  - Preuves : pytest 1951, les huit suites Unity sur la carte (`test_processors` 75, `test_chains_volvo` 89, `test_runlevel` 39, `test_remote_source` 37, `test_combus_loopback` 103, `test_peer_link` 102, `test_remote_link` 3, `test_one_type` 4), le banc à deux cartes 53/53, un mutant par correction.
- **La traction devient un module du cœur** (décisions du 2026-12-22, fait le 2026-12-23). Les blocs étaient écrits dans `dumper_truck/blocks/`, pas réutilisables par un autre type :
  - le code dans `core/system/modules/traction/` (`traction`, `engine`, `cruise`, `subgear`, `drivetrain`), avec sa doc (`README.md`) ; ses chaînes y sont des modèles `protected: chain` ;
  - les flags : `HAS_SIM_TRACTION` (le module : `traction` et `engine`), `HAS_SIM_CRUISE` et `HAS_SIM_SUBGEAR` (ses sous-modules) ;
  - la config : une table d'énumération (`enum class Drivetrain` dans `drivetrain.h`, pas dans `include/`, déprécié) ; chaque bloc la reçoit dans sa config (`drivetrain: Drivetrain::VOLVO_A60H`). Les presets à part, dans `core/config/drivetrain/` : `engines/volvo_d16.h`, `gearboxes/allison_6630.h`, et `drivetrains.cpp` qui les assemble avec les sous-vitesses. Si le projet grandit, on remplacera la table par autre chose ;
  - la dumper garde des copies de ses quatre chaînes, qui ne changent que la config (son profil et ses réglages du camion), et `sim_switch` ;
  - **le frein d'inversion sort du module** : il vit sans la traction du module pourvu qu'une chaîne écrive `DIRECTION_BUS` et `TRACTION_BUS`. Un modèle passe-partout dans `core/config/combus/chains/brake.cbchain` (flag `HAS_SIM_BRAKE`), la dumper garde le sien ;
  - le hook lit les en-têtes d'un module qui déclarent un bloc **ou une énumération** (`drivetrain.h` n'a pas de bloc) ; la liste des en-têtes lus par les chaînes est une fonction du hook (`_chain_headers`), que le test singe réutilise pour choisir un autre énumérateur ;
  - preuves : les chaînes générées par env identiques à celles d'avant le déménagement (Volvo et `test_chains_volvo` : 16 ; `test_processors` et `test_runlevel` : 9 ; aucune ailleurs), pytest 1957 : l'en-tête d'enum lu (son mutant mord) ; la modularité (`test_traction_module.py`, les vraies chaînes du dumper avec les flags de la Volvo : chaque sous-flag allume sa chaîne et rien d'autre, sans `HAS_SIM_TRACTION` aucune chaîne du module, le C++ généré compile ; deux mutants sur les `requires` mordent) ; les huit suites Unity aux mêmes comptes ; un mutant du profil (le A60H sans sous-vitesses : 6 échecs dans `test_chains_volvo`).
- Le module feux et le module son ne sont pas branchés : ils liront ces bus le jour venu.
- **Brancher le vrai variateur (ESC) en sortie de la traction** : `TRACTION_BUS` est la commande des roues, il restera à le mener au pilote moteur. **Hors de ce chantier** : il attend d'abord une implémentation matérielle (propriétaire, 2026-12-22). C'était le dernier point de l'ancien `SimDev` (`deferred_features.md`), retiré.

## 7. Tests

- `test_chains_volvo` : chaque fonction de `drivetrain.h`, chaque bloc seul (traction, moteur, régulateur, sous-vitesses) sur une horloge simulée, puis les vraies chaînes de la dumper de bout en bout (les passages un par un jusqu'en 6e, le régime borné, le régulateur, les sous-vitesses, le minimal).
- `test_processors` : le frein d'inversion à la vitesse de manœuvre.
- pytest : `ENGINE_LOAD_BUS` entre dans la liste vivante des analogiques dont la valeur sûre n'est pas le neutre (comme `ENGINE_RPM_BUS`).

<!-- EOF WIP - Traction.md -->
