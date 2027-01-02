# WIP - Hardware ports

La norme matérielle : décrire une carte par ses ports, comme des connecteurs, avec ce que chacun sait faire, et réclamer ses broches sans équivoque. Ouvert le 2026-12-29 (propriétaire : « un gros rework, à part, mais nécessaire maintenant ») ; WIP Master §2, ordre 5. Reprend les idées d'origine du WIP Master §3 bis.

**Son épreuve : la carte son et lumière, définie par IA à partir de son schéma PDF** (propriétaire, 2026-12-29 : « un bel exercice d'application du projet au grand public »). La norme est réussie quand une IA, avec le schéma et la doc, écrit la description de la carte sans équivoque, et que le boot refuse ce qui ne tient pas.

**Le périmètre** : en C++ d'abord, dans la forme du builder de configuration YAML (WIP Master §3, ordre 8), qui n'aura plus qu'à produire les tables.

Tout est **à décider** : rien n'est validé au-delà du principe.

---

## 1. L'état des lieux (analyse du 2026-12-29, en lecture seule)

**Ce qui existe.**
- La carte ([ESP32_8M_6S.h](../src/machines/config/boards/ESP32_8M_6S.h), [.cpp](../src/machines/config/boards/ESP32_8M_6S.cpp)) décrit ses ports **par famille** : une structure et un tableau par famille (`DriverPort` M-1A…4B, `ServoPort` SRV-1A…3B, `SwitchPortCfg`, `VBatSenseConfig`), plus des broches en constantes (UART, frein, EN/SLP/FLT).
- La machine ([envCfg.cpp](../src/machines/config/machines/volvo_A60H_bruder/board/mainboard/ESP32_8M_6S/envCfg.cpp)) branche ses devices sur ces ports, et déclare ses ports de communication (`comPorts[]`).
- Le registre des broches ([pin_reg.cpp](../src/core/system/hw/pin_reg.cpp)) : une broche est réclamée quand un device s'initialise ; un conflit arrête la carte (réclamation critique) ou saute le device (sinon) ; un partage est permis entre réclamants du même rôle (frein, EN, SLP, FLT d'une banque de drivers).
- La capacité d'un port (`PortCap`, un masque) existe déjà, pour les `DriverPort` seulement (étape (a) des feux) ; et le fournisseur de ports (`port_provider.h`), pour un expandeur.

**Les faiblesses relevées.**
1. **La priorité est l'ordre d'init, et cet ordre contredit la règle écrite.** [pin_reg.h:16-17](../src/core/system/hw/pin_reg.h#L16-L17) dit que l'UART et le ComBus réclament en premier ; en vrai `hw_init()` (drivers, servos) passe avant `output_init()`, qui ouvre les liens ([init.cpp:103-109](../src/machines/init/init.cpp#L103-L109)), et l'UART réclame en critique ([uart_port.cpp:129-130](../src/core/system/hw/transport/uart_port.cpp#L129-L130)). Un driver mal configuré sur la broche 18 la gagnerait, puis le lien arrêterait la carte : la faute serait signalée du mauvais côté.
2. **Un port déclaré n'est pas réclamé** : seules les broches d'un device utilisé le sont. L'UART0 de debug est ouvert sans broches (`-1, -1`, [sys_init.cpp:51](../src/machines/init/sys/sys_init.cpp#L51)) : GPIO 1 et 3 jamais protégées. Le modèle `POWER_SW` ([envCfg.cpp:115-134](../src/machines/config/machines/volvo_A60H_bruder/board/mainboard/ESP32_8M_6S/envCfg.cpp#L115-L134)) redéclare la broche 19 de SRV-1A en `DriverPort` : un connecteur décrit deux fois, invisible tant que les deux ne sont pas utilisés.
3. **L'UART est sur-défini.** `comPorts[0]` « USB » ([envCfg.cpp:174](../src/machines/config/machines/volvo_A60H_bruder/board/mainboard/ESP32_8M_6S/envCfg.cpp#L174)) n'est jamais ouvert par lui (le debug ouvre `Serial` en direct) ; `SerialExt` ([ESP32_8M_6S.h:105](../src/machines/config/boards/ESP32_8M_6S.h#L105)) n'est utilisé nulle part ; le numéro d'UART est écrit dans `ComPortCfg` et redéduit du pointeur `Serial` ([uart_port.cpp:126-128](../src/core/system/hw/transport/uart_port.cpp#L126-L128)).
4. **Des broches jamais réclamées** : les mesures de batterie (36, 39, 35), les switches, les `sensePin` des servos.
5. **Du code mort et des rôles vides** : `esc_init()` n'est appelé nulle part, et teste `PinOwner::Esc`, que personne ne réclame ([esc_dev.cpp:100](../src/core/system/hw/dev/esc_dev.cpp#L100)) ; `pin_claim_batch()` et `PinDesc` (une table de broches par carte) jamais utilisés ; `PinOwner::Light`, `NeoPixel`, `Shaker`, `Sound`, `ServoIn`, `Switch` sans réclamant.
6. **Un refus est un arrêt muet, ou une carte qui continue sans le dire** : `while (true)` ([pin_reg.cpp:126](../src/core/system/hw/pin_reg.cpp#L126), [:141](../src/core/system/hw/pin_reg.cpp#L141), [drv_dev.cpp:95](../src/core/system/hw/dev/drv_dev.cpp#L95), le parent d'un clone introuvable), contre la règle du projet (une alerte ou un blocage au boot, remonté par le retour de santé) ; le watchdog peut redémarrer en boucle. À l'inverse, une config des drivers refusée par `checkDrvHwConfig` fait seulement sortir `dcDriverInit` ([drv_dev.cpp:184-187](../src/core/system/hw/dev/drv_dev.cpp#L184-L187)) : un log « FATAL », puis la carte démarre sans moteur, rien ne remonte à la santé. Le `while(1)` de [hw_init.cpp:29](../src/machines/init/hw/hw_init.cpp#L29) est dans `checkHwConfig()`, une fonction `static` jamais appelée : du code mort (relu le 2026-12-29).
7. **Les contraintes du contrôleur ne sont pas décrites** : rien ne vérifie les broches en entrée seule (34 à 39), les broches de strapping (0, 2, 12 et 15 servent de PWM ou de frein : ça marche, mais c'est fragile au boot), l'ADC2 inutilisable avec le WiFi (ESP-NOW arrive).
8. **L'expandeur n'a pas de registre** : deux devices sur un même canal ne sont pas vus (WIP Light rework, point 9).

**Le cas de la carte son.** Ses connecteurs sont génériques : un même connecteur à 3 broches sert de sortie servo, d'entrée numérique, d'entrée RC ou de sortie on/off. Aujourd'hui un port est une famille : il faudrait le redéclarer dans chaque famille, comme `POWER_SW`. C'est l'équivoque à normer.

---

## 1 bis. Les acquis du chantier des feux, à respecter (mergés le 2026-12-29)

Construits pendant le chantier des feux (WIP Light rework §3 nonies et étape (d)), validés par le propriétaire. La norme les généralise, elle ne les défait pas.

- **`hw_update`, deux couches** ([hw_update.h](../src/core/system/hw/hw_update.h)) : il ne connaît que les modes (`SLEEP`, `STANDBY`, `ARMED`, `DRIVEN`) et les politiques par run level (`kHwMotorPolicy`, `kHwLightPolicy`, `kHwAlwaysPolicy`, ou `DcDevice::policy`) ; un **backend par famille** (`HwBackend`, `dc_backend` aujourd'hui) sait réaliser chaque mode sur son matériel. Une API générale ne porte jamais un nom « DC » (propriétaire). `STANDBY` et pas `DISABLED` : l'Arduino de l'ESP32 définit déjà une macro `DISABLED`.
- **La capacité appartient au port, pas au device** (`PortCap`, un masque : `TWO_WAY_PWM`, `ONE_WAY_PWM`, `ON_OFF`, `SERVO_SIG`) : derrière un même connecteur, un pont en H, un MOSFET sur une broche PWM ou un relais. Le port dit ce qu'il sait faire, le device ce qu'il demande (`signal`), le boot vérifie l'accord (`dc_dev_problem()`). Pas de `static_assert` sur la config : une alerte ou un blocage au boot (règle du projet).
- **Le fournisseur de ports** ([port_provider.h](../src/core/system/hw/port_provider.h)) : un expandeur s'inscrit au boot (un nom, un verbe : un niveau sur un canal), s'il a démarré sa puce. Un port le désigne par **une structure dédiée, en champ optionnel** (`std::optional<PortExpander> expander`), pas par des champs à plat : la même structure servira toutes les familles de ports, et grandira avec les réglages d'un canal (propriétaire). Les réglages de la puce (adresse I2C, fréquence commune) restent dans son module. Un device sur un expandeur ne passe ni par DcMotorCore, ni par PwmBroker, ni par le registre des broches. **La PCA9685 arrive** : l'étape (e) des feux en fera le premier vrai fournisseur, sur la branche `light-rework`.
- **Un `DcDevice` sans pont en H** : `ON_OFF` (une sortie simple, sans canal LEDC), commandé par un canal numérique (`digitalChannel`, ou `comChannel` analogique : exactement l'un des deux). Le modèle `POWER_SW` (envCfg.cpp) est le cas d'école d'un device sur un port d'une autre famille : provisoire, en attendant les ports logiques.
- **Les sorties d'un module passent par un canal `BOARD`** : le module de feux écrit le niveau d'une lampe sur un canal à elle, que son `DcDevice` lit comme un moteur. Le module ne connaît jamais une broche ; la technologie (broche, PWM, expandeur) reste rangée avec les devices.
- **Une sortie peut aussi être un enable matériel** : `LIGHT_OFF` est un switch virtuel qui pourra sortir sur la broche EN d'un circuit, par un device on/off qui lit le canal (`polInv` pour un EN actif bas, `kHwAlwaysPolicy`).
- **Les canaux qu'un type peut ne pas avoir** : `combus_opt.h` (généré) donne un identifiant facultatif par modèle du catalogue (`combus::opt::BEACON_BUS`), lu par les surcharges `std::optional` de `combus_access.h`. Un canal qu'un module ne peut pas omettre reste lu en direct : son absence est une erreur au build, voulue.
- **L'allocation au boot, sans limite arbitraire** : les états d'une table (lampes, gyrophares) sont alloués une fois au boot à la taille de la table (`new (std::nothrow)`), comme les drivers des moteurs. Pas de `kMax` sans raison matérielle (propriétaire).
- **Les structures longues** : segmentées par des petits titres de groupe (`// The port`, `// Controller's pins`, `// Driver capability`) ; **ne jamais réordonner leurs champs** (les configs utilisent des initialiseurs désignés, dans l'ordre de déclaration). Les commentaires restent neutres : « Controller's pins », « the controller », jamais « ESP32 » hors du code qui en dépend.
- **Le compilateur xtensa** refuse parfois `inline constexpr` au niveau d'un namespace : `static constexpr` (README du builder, §7).

---

## 2. Les pistes (à décider)

1. **Un port = un connecteur physique, décrit une fois** : son nom sérigraphié, ses broches, un masque de capacités étendu à toutes les familles (sortie servo, entrée numérique, entrée PWM/RC, on/off, PWM simple, pont en H, entrée analogique, UART…). Une seule table de ports par carte. Le connecteur normé du §3 bis (un JST PH à 2, 3 ou 4 broches, le principe Grove) en est la forme matérielle.
2. **Un usage = un device qui désigne un port et demande une capacité** : la règle de `PortCap` (le port dit ce qu'il sait faire, le device ce qu'il demande, le boot vérifie l'accord), généralisée à toutes les familles. Le port logique (`DC_OUT_3`) du §3 bis : la machine ne cite que lui.
3. **La priorité déclarée, pas l'ordre d'init** : d'abord ce que la carte se réserve (le debug, les broches internes, les liens), puis les devices ; une broche réclamée au nom de son port, même sans device. Un connecteur décrit deux fois devient un refus au boot.
4. **Un profil du contrôleur** (entrée seule, strapping, ADC1 ou ADC2, broches de la flash), vérifié au boot contre les capacités demandées ; ses sources au §3.
5. **Un refus remonté** (log, puis état de santé) au lieu du `while (true)`.
6. **Le ménage** : `esc_init`, `PinDesc`, les rôles vides, `SerialExt`, une seule source pour le numéro d'UART.
7. Et ce que le §3 bis avait déjà : les tables de comportement au run level, l'harmonisation des noms (`DcDevice`/`DriverPort`, `SrvDevice`/`ServoPort`…), un seul champ « canal » par device, un device sur un port d'une autre famille, le coup de frais sur `drv_dev`.

---

## 3. Les sources des capacités d'un contrôleur (question du propriétaire, 2026-12-29)

Une source fiable pour le profil d'un contrôleur : ce qu'on trouve, vérifié sur le poste le 2026-12-29.

- **PlatformIO ne la donne pas.** Le manifeste d'une carte (`esp32dev.json`, dans `~/.platformio/platforms/espressif32/boards/`) dit le MCU, la fréquence, la flash, la RAM, la connectivité : aucune broche.
- **La variante Arduino** (`framework-arduinoespressif32/variants/esp32/pins_arduino.h`) : seulement les broches par défaut (TX/RX 1/3, SDA/SCL 21/22, SPI, les noms `A*` et `T*`). Pas les contraintes.
- **Les en-têtes « SoC » d'ESP-IDF, livrés avec le framework Arduino** (`framework-arduinoespressif32/tools/sdk/esp32/include/soc/esp32/include/soc/`), la source la plus fiable et lisible par un programme, une par puce (esp32, s2, s3, c3…) :
  - `soc_caps.h` : `SOC_GPIO_PIN_COUNT` (40), `SOC_GPIO_VALID_GPIO_MASK` (24 et 28 à 31 n'existent pas), `SOC_GPIO_VALID_OUTPUT_GPIO_MASK` (34 à 39 en entrée seule), `SOC_UART_NUM` (3), `SOC_I2C_NUM` (2), `SOC_LEDC_CHANNEL_NUM`, `SOC_RTCIO_PIN_COUNT`, `SOC_TOUCH_SENSOR_NUM` ;
  - `adc_channel.h` : quelle broche sur ADC1 ou ADC2 ;
  - `gpio_sig_map.h` et `io_mux_reg.h` : la matrice GPIO (sur l'ESP32, un UART, un I2C ou un PWM se route sur presque toute broche) et les fonctions directes de chaque broche ;
  - `uart_channel.h`, `touch_sensor_channel.h` : les broches natives de ces périphériques.
- **Ce qu'aucun en-tête ne dit** : les broches de strapping (0, 2, 5, 12, 15), les pull internes (absents sur 34 à 39), la règle de l'ADC2 avec le WiFi. Source : la fiche technique et le manuel de référence d'Espressif (texte, pas de format machine).
- **Corrigé le 2026-12-30** (relu dans les en-têtes) : les broches de la flash sont dans `spi_pins.h`, qui donne les broches IO_MUX du SPI de la flash (`SPI_IOMUX_PIN_NUM_CLK` 6, `MISO` 7, `MOSI` 8, `HD` 9, `WP` 10, `CS` 11). Ce sont des broches prises par le module, pas une capacité « SPI » (propriétaire : elles sont occupées). Le LEDC a 16 canaux : `SOC_LEDC_CHANNEL_NUM` = 8 par mode, et `SOC_LEDC_SUPPORT_HS_MODE` = 1, donc deux modes.
- **D'autres familles de contrôleurs** : ST publie « STM32 Open Pin Data » (un XML de chaque broche et de ses fonctions alternatives, celui de CubeMX) ; Zephyr décrit le brochage de nombreux MCU en devicetree (`pinctrl`). Un modèle si le projet sort un jour de l'ESP32.

**Décidé le 2026-12-29** (propriétaire) : **un fichier par contrôleur, gardé dans le projet et soigné**, ses listes faites au cas par cas. Sa forme : §5, question 3.

**Les paramètres du contrôleur dispersés dans le code** (relevé du 2026-12-29), à rassembler dans ce fichier (propriétaire : un fichier de définition unique) :
- le nombre d'UART : `UartHwChannelMax` = 3 ([uart_port.h:101](../src/core/system/hw/transport/uart_port.h#L101)), et la table index → `Serial` de `uart_serial_for()` ([uart_port.cpp](../src/core/system/hw/transport/uart_port.cpp)) ;
- les broches par défaut de l'UART0 : `Txd0Pin` / `Rxd0Pin` = 1 / 3, rangées dans la carte ([ESP32_8M_6S.h](../src/machines/config/boards/ESP32_8M_6S.h)) ;
- la taille du registre des broches : `PinRegMaxEntry` = 32, rangée dans la carte, commentée « ESP32 has 40 GPIOs » ;
- la pleine échelle de l'ADC : `ADC_MAX_COUNT` = 4095 ([const.h:20](../include/const.h#L20)) ;
- la référence de l'ADC : `AdcRefVoltage` = 3,3 V, dans la carte ; elle dépend aussi de l'atténuation de l'ADC, que le code ne règle nulle part.

Hors du projet : `PwmBroker` (librairie externe) lit `LEDC_CHANNEL_MAX` d'IDF directement. On la laisse : c'est le broker qui alloue les canaux PWM, et le fichier du contrôleur ne les compte pas (propriétaire, 2026-12-30 : sinon les responsabilités s'éparpillent, et il faudrait modifier les librairies tierces).

---

## 4. La carte son, l'épreuve

À faire quand la norme est posée : son schéma PDF, puis sa description par IA, comme le ferait un utilisateur du grand public. On en tirera un guide : décrire une carte à partir de son schéma.

## 5. Décisions du 2026-12-29 (propriétaire) et questions ouvertes

**1. Le découpage : décidé.** Les pistes 1 à 6 ; la piste 7 (tables de comportement au run level, `DevChannel` unique, coup de frais sur `drv_dev`) reste au builder YAML. Une branche `hardware-ports`, en étapes, chacune avec ses règles et ses tests :
- (a) le fichier du contrôleur et son test ; ne touche ni `DriverPort`, ni `PortExpander`, ni `port_provider`, ni `pin_reg` ;
- (b) une table de ports par carte, et des devices qui désignent un port et demandent une capacité (pistes 1 et 2) ; migration de `ESP32_8M_6S` et de la Volvo ; les nouveaux noms choisis là, sans renommage en masse de ce que l'étape ne touche pas ;
- (c) la priorité déclarée et le refus remonté (pistes 3 et 5) : la carte réserve d'abord ses broches (le debug, les liens, les broches internes), un port réclame ses broches même sans device, un connecteur décrit deux fois est refusé ;
- (d) le profil du contrôleur vérifié au boot (piste 4) ;
- (e) le ménage (piste 6) ;
- (f) l'épreuve : la carte son.

**Avec la PCA9685** : (a) ne touche aucune structure, donc l'étape (e) des feux peut être mergée pendant ce temps. (b) part alors d'un `main` qui a déjà la PCA9685 : c'est la norme qui s'y adapte, `light-rework` n'a rien à rebaser. `PortExpander` reste tel quel : le port générique le portera en champ optionnel.

**2. La carte son : décidé.** Pas d'env propre à la carte. Elle est décrite de façon générique dans `boards/` (ses capacités, ses broches), puis instanciée comme une carte d'un nœud de dumper. Plusieurs cartes peuvent remplir le même rôle, une seule active à la fois, pour qu'on puisse les échanger. Le choix passe par le flag `BOARD_*`, comme dans `mainboard.h`. Pas de `sound_node_*` (CLAUDE.md). La carte physique existe, non branchée : un ESP32 classique, comme les modules de test.
- **Le niveau de l'instance : décidé** (2026-12-29). Par machine, `volvo_A60H_bruder/board/<sorte>/<CARTE>/envCfg`. Il n'y a que deux sortes de cartes, la carte mère et l'extension (`IS_MAINBOARD` / `IS_EXT_BOARD`), qui séparent les deux comportements. Pas de rôle par fonction (son, feux) : une carte peut tenir plusieurs fonctions, et un rôle par fonction serait compliqué à gérer. La carte son sera donc une extension.
- **Constaté** : [volvo_A60H_bruder.h:85-86](../src/machines/config/machines/volvo_A60H_bruder/volvo_A60H_bruder.h#L85-L86) inclut `ext_board/ext_board.h` sous `IS_EXT_BOARD`. Ce fichier n'existe pas, et son chemin ne suit pas celui de la carte mère (`board/mainboard/`). Aucun build ne le voit : `test_node_extboard` n'est jamais compilé, seul le hook le lit. À créer à l'étape (f), en `board/extboard/extboard.h`, sur le modèle de `mainboard.h`.

**3. Le fichier d'un contrôleur : décidé.** Un en-tête C++ par famille de puces (`src/core/system/hw/controllers/esp32/esp32.h`, revu le 2026-12-30, R12) : une table `static constexpr` indexée par GPIO, plus les limites de la puce (UART, LEDC, I2C). On ajustera si besoin. Le YAML vient plus tard, avec le builder.
- Revu le 2026-12-30 : une ligne est un masque brut de capacités, chacune absente, capable, interdite ou à risque ; le détail et le test sont au §6.
- Le test : une suite Unity (`test_controller`) qui inclut les en-têtes SoC et compare la table à leurs macros. Aucun analyseur Python ne lit du C++.
- Les paramètres du contrôleur dispersés dans le code (relevé au §3) y sont rassemblés.

**La sévérité au boot : décidée.** Un refus pour un défaut franc, une alerte pour un « peut-être » (elle reste utile au debug). Elle se lit sur la ligne de la broche (§6, R4) :
- une capacité absente (une sortie sur une broche en entrée seule) ou interdite : refus ;
- une capacité à risque (une broche de strapping qui sort : `ESP32_8M_6S` utilise 0, 2, 12 et 15, et ça marche) : alerte ;
- l'ADC2 avec le WiFi ou ESP-NOW actifs : refus. Avec le Bluetooth seul (la PS4) : à vérifier dans la fiche avant d'écrire la règle.

**Le module de l'`ESP32_8M_6S` : vérifié le 2026-12-30** (propriétaire). C'est une devboard NodeMCU 38 broches avec un WROOM-32, comme les bancs (R12) : pas de PSRAM, donc les broches 16 et 17 de SRV-2B et SRV-3B sont libres. La crainte d'un WROVER est levée.

---

## 6. L'étape (a) : les règles du fichier du contrôleur (2026-12-30)

Écrites selon ia-guidelines §3.7, revues par le propriétaire le 2026-12-30. Chaque macro citée existe dans les en-têtes SoC installés (IDF 4.4, `espressif32@6.7.0`).

**R1 — Un dossier par famille de puces, choisi par la cible du build.** `src/core/system/hw/controllers/esp32/esp32.h` décrit les puces de la famille ESP32 (R12). Un en-tête neutre, `controller.h`, l'inclut selon la cible de l'IDF (`CONFIG_IDF_TARGET_ESP32`). Une cible sans fichier arrête la compilation par un `#error` qui la nomme : ce n'est pas un contrôle de la config, c'est le firmware qui ne connaît pas la puce, et rien ne peut démarrer (propriétaire : d'accord).
*Exemple* : un build pour l'ESP32-S3 s'arrête sur « no controller file for this target ».

**R2 — Le reste du code ne voit qu'une interface neutre** (`controller::`, nom à valider). Seuls le fichier de la puce et le code qui en dépend disent « ESP32 ».
*Exemple* : la taille du registre des broches s'écrit `controller::kPinCount`.

**R3 — Une ligne par GPIO, de 0 à `SOC_GPIO_PIN_COUNT − 1`, sans trou.** Une ligne vide veut dire que la broche n'existe pas.
*Exemple* : la ligne 24 est vide.

**R4 — Les capacités sont écrites en brut, broche par broche**, y compris celles qui passent par la matrice GPIO : pas de règle de routage, des lignes qu'une IA peut remplir (propriétaire). Chaque capacité a trois états sur une ligne :
- **absente** : la broche ne sait pas le faire ;
- **interdite** (un préfixe, `!` dans la forme texte) : la broche le sait, mais ne doit pas le faire. C'est un refus au boot ;
- **à risque** (un autre préfixe, `~` dans la forme texte) : une broche exotique, avec beaucoup de « si » et de « sauf si ». C'est une alerte bienveillante au boot, sans logique pour le cas particulier, et franche sur l'usage.

Une capacité a un seul état par ligne. En C++, une ligne porte trois masques : capable, interdite, à risque.

La liste des capacités proposée (on ajustera) :

| Groupe | Capacités |
|---|---|
| Numérique | `IN`, `OUT`, `PULL_UP`, `PULL_DOWN` |
| Analogique et spécial | `ADC1`, `ADC2`, `DAC`, `TOUCH`, `RTC` |
| Matrice, en sortie | `PWM` (servo, moteur, lampe), `UART_TX`, `CAN_TX`, `SPI` |
| Matrice, en entrée | `UART_RX`, `CAN_RX`, `PULSE_IN` (entrée RC) |
| Matrice, dans les deux sens | `I2C` |

*Exemples* :
- GPIO 21 : `IN OUT PULL_UP PULL_DOWN PWM UART_TX UART_RX CAN_TX CAN_RX I2C SPI PULSE_IN` ;
- GPIO 34 : `IN ADC1 RTC UART_RX CAN_RX PULSE_IN` (pas de pull, pas de sortie) ;
- GPIO 12, une broche de strapping : `… ~OUT ~PWM !PULL_UP` (le niveau et le pull au boot, à relever dans la fiche).

**R5 — Une broche prise par un support (module ou devboard) est occupée (`BUSY`) : toutes ses capacités deviennent interdites.** Un fichier par module, la carte nomme son support le plus proche (R12). L'étape (a) n'écrit que le WROOM-32E (6 à 11, 20, 37 et 38 occupées). Relu à la fiche (tableau 6-1, note 9) : un pull mis par le firmware ne compte pas au moment des straps, pendant un reset chaque broche reprend son pull par défaut ; un module n'interdit donc pas un pull de la broche 12, ce sont les circuits branchés dessus qui comptent (les capacités d'une broche de strapping sont toutes à risque).
*Exemple* : sur un WROVER, 16 serait occupée aussi (fiche du WROOM-32E, note 3).

**R6 — Les limites de la puce, seulement celles que le projet utilise et que personne d'autre ne tient** : 3 UART (`SOC_UART_NUM`), 2 I2C (`SOC_I2C_NUM`), un ADC sur 12 bits (`SOC_ADC_MAX_BITWIDTH`, donc une pleine échelle de 4095). Les canaux PWM restent au broker (§3).
*Exemple* : `controller::kAdcMaxCount` vaut 4095 parce que la largeur est de 12 bits.

**R7 — Un test garde la table** (une suite Unity, `test_controller`) :
- `IN`, `OUT`, `ADC1`, `ADC2`, `DAC`, `TOUCH` et `RTC` sont comparées aux macros SoC, dans les deux sens (`SOC_GPIO_VALID_GPIO_MASK`, `SOC_GPIO_VALID_OUTPUT_GPIO_MASK`, `ADCn_GPIOxx_CHANNEL` et `ADCn_CHANNEL_m_GPIO_NUM`, `DAC_GPIOxx_CHANNEL`, `TOUCH_PAD_GPIOxx_CHANNEL`, `RTCIO_GPIOxx_CHANNEL`) ;
- les capacités de la matrice sont vérifiées par leur direction : `UART_TX`, `CAN_TX`, `PWM`, `SPI` et `I2C` demandent `OUT` ; `UART_RX`, `CAN_RX` et `PULSE_IN` demandent `IN` ;
- une capacité dans deux états à la fois fait échouer le test ;
- `PULL_UP`, `PULL_DOWN`, les interdits et les risques sont marqués « non testés : la source est la fiche » ;
- chaque vérification est prouvée par un mutant ;
- un échec nomme la broche et la capacité.

*Exemple* : `CAN_TX` sur la 34 donne « GPIO34 CAN_TX without OUT ».

**R8 — Une seule source pour chaque paramètre du contrôleur** : les paramètres dispersés (§3) passent dans le fichier de la puce et disparaissent de leur ancienne place.

| Aujourd'hui | Devient |
|---|---|
| `UartHwChannelMax` = 3 | `SOC_UART_NUM` |
| `UartMaxPorts` = 3, la taille du pool d'UART | le nombre d'UART de la puce |
| `Txd0Pin` / `Rxd0Pin` = 1 / 3, dans la carte | les broches directes de l'UART0 (`UART_NUM_0_TXD/RXD_DIRECT_GPIO_NUM`) |
| `ADC_MAX_COUNT` = 4095 | R6 |
| `PinRegMaxEntry` = 32 | le nombre de GPIO de la puce, 40 : une raison matérielle, pas un `kMax` |

Restent à leur place : `UartMaxBaud` (le plafond de la carte, qui dépend de son électronique) et `uart_serial_for()` (les objets `Serial` de l'Arduino).
*Exemple* : `ESP32_8M_6S.h` ne déclare plus `Txd0Pin`.

**R9 — La pleine échelle de l'ADC vient de la puce : c'est la valeur par défaut et le plafond** (propriétaire). Une carte peut la redéfinir plus bas ; au-dessus, ce sera un refus à l'étape (d). Pour l'étape (a), elle reste à 3,3 V (R10). La vraie valeur, qui dépend de l'atténuation de l'ADC, sera relevée dans la fiche et soumise au propriétaire.
*Exemple* : `ESP32_8M_6S` ne déclare rien et prend la valeur de la puce.

**R10 — Le firmware ne change pas de comportement.** La preuve : pytest inchangé, les 10 envs compilent, les 10 suites Unity passent, et le journal du registre des broches au boot est le même, sauf sa capacité (32 → 40).
- **Constaté au code** : `pin_reg_dump()` n'est appelé nulle part, et le boot n'affiche jamais le registre. La preuve du journal est remplacée : le firmware du Volvo flashé sur la carte de test boote sans aucune ligne `[pin_reg]` ni `[UART_PORT]` d'erreur, et ses 8 drivers s'attachent sur les mêmes broches.

**R11 — Une broche est désignée par l'identifiant de son contrôleur, celui de sa fiche et de ses registres** (propriétaire, 2026-12-30). Jamais par sa position sur le boîtier ou sur le module, jamais par un nom de carte (`D4`, `A0`, la sérigraphie).
- **Une définition par puce** : chaque ligne porte le nom de la broche dans la fiche (`GPIO12` sur l'ESP32 ; plus tard, sur un ATSAM ou un STM32, le port et le bit, `PA05`). Dans le code, une broche est l'index de sa ligne.
- **Un mappeur par support** (module ou devboard), plusieurs par puce : le nom de chaque broche de la puce sur ce support (`IO0`, `SENSOR_VP`, une sérigraphie). Sans table, il est symétrique : le nom de la puce. Pour l'instant, celui du WROOM-32E est symétrique.
- **Le mappeur ne remplace pas les broches occupées** : un support peut nommer une broche occupée (l'ESP32-DevKitC sort GPIO6 à GPIO11, ceux de la flash, sous les noms `SD2`, `CMD`, `CLK`…). Les deux faits vivent dans la même structure, celle du support.
- **Un garde au build** : si le cœur Arduino remappe les broches d'une carte (`BOARD_HAS_PIN_REMAP` sans `BOARD_USES_HW_GPIO_NUMBERS`, l'Arduino Nano ESP32), `controller.h` arrête la compilation. `pinMode(2)` y viserait D2, pas GPIO2. La macro vient d'un flag de build (le manifeste de la carte) : elle est vue partout.
- **Les positions** (patte du boîtier, patte du module) sont des faits du boîtier ou du module. Elles iront dans leur table si le guide ou les logs en ont besoin.

*Exemple* : la patte 25 du WROOM-32E, marquée « IO0 », s'écrit `0` ; les logs l'affichent `GPIO0` (`controller::pinName`), ou son nom sur le support (`controller::carrierName`).

**R12 — Quatre niveaux, chacun dans ses fichiers** (propriétaire, 2026-12-30) :

| Niveau | Exemple | Fichier | Ce qu'il dit | Sur quoi il repose |
|---|---|---|---|---|
| la puce | ESP32-D0WD-V3 | `controllers/esp32/esp32.h` | une ligne par GPIO : son nom, ses capacités | rien |
| le module | ESP32-WROOM-32E | `controllers/esp32/modules/` | ses broches occupées, le nom des GPIO sur lui | une puce |
| la devboard | ESP32-DevKitC V4 | `controllers/esp32/devboards/` | ce qu'elle prend en plus, le nom des GPIO sur elle | un module, ou directement une puce |
| la carte du projet | ESP32_8M_6S | `machines/config/boards/` | ses ports, plus tard | le support le plus proche |

- **Pas de clone de puce** (propriétaire) : chaque puce de la famille est écrite en entier. Toutes dérivent du D0WD-V3, la puce nue (rien dans son boîtier), et le fichier le dit. Une puce ne diffère de lui que par les broches de sa mémoire intégrée, toutes interdites (fiche v5.3, tableau 2-5) : le D0WDRH2-V3 (2 Mo de PSRAM : GPIO6, 7, 8, 9, 10, 16) et l'U4WDH (4 Mo de flash : GPIO6, 7, 8, 11, 16, 17 ; 9 et 10 libres). Le test le vérifie, avec la liste du tableau réécrite comme oracle. Pas écrits : les modèles NRND et EOL (tableau 1-1), les mêmes lignes que le D0WD-V3 quand rien n'est dans leur boîtier.
- **Le module et la devboard ne se confondent jamais** : deux sous-dossiers, et une sorte dans le code (`ControllerCarrier::kind`, `MODULE` ou `DEVBOARD`). Un module repose sur une puce, et sur rien d'autre ; une devboard sur un module ou sur une puce, exactement l'un des deux, jamais sur une autre devboard (`carrierProblem`).
- **Tous les niveaux parlent des GPIO de la puce** : aucun ne renumérote. Le long de la chaîne, une broche est occupée si un niveau la prend (ou si elle n'existe pas) ; son nom est celui du niveau le plus proche qui la nomme, sinon celui de la puce ; ses capacités sont celles de sa puce, un support ne change pas le silicium.
- **Une broche peut être nommée et occupée** : l'ESP32-DevKitC sort GPIO6 à 11 (la flash) sous les noms `SD2`, `CMD`, `CLK`…
- **Une famille de plus** (un ESP32-C3) : un dossier `controllers/esp32c3/`, la même forme, une ligne de plus dans `controller.h`. Ses faits sont à relever dans sa fiche ; à savoir déjà : pas de Bluetooth classique, donc pas de manette PS4.
- **Vu au test, corrigé avant le commit** : `isBusy()` disait libre une broche qui n'existe pas (une ligne vide n'a rien d'interdit) ; une broche qui n'existe pas compte maintenant comme occupée.
- **Les cartes du projet** (propriétaire, 2026-12-30) : les bancs de test et l'`ESP32_8M_6S` reposent sur une devboard clone « NodeMCU 38 broches » (`devboards/nodemcu32_38.h`), qui porte un ESP32-WROOM-32 sans E (`modules/wroom32.h`). Sans fiche : la puce est une D0WD-V3 rev v3.1 et la flash 4 Mo externe (esptool sur la carte de test) ; les broches occupées sont celles du 32E (6 à 11 pour la flash, sorties en SD0 à SD3, CMD, CLK ; 20, 37 et 38 non sorties). LED sur GPIO2 et bouton BOOT sur GPIO0 : déjà à risque sur la puce, rien de plus sur la devboard.

**Pour l'étape (b)** : les ports désigneront leurs broches par le nom du contrôleur, pas par un nombre nu (§7, Rb6).

**Laissé à la décision du propriétaire** (étape (a)) :
- la suite `test_combus_loopback` garde une copie morte de `UartMaxPorts` dans son `config/config.h` : personne ne la lit ;
- la carte ne nomme pas encore son support : à l'étape (d) ; celui de l'`ESP32_8M_6S` est connu (la NodeMCU 38 broches, ci-dessus).

**Pour l'étape (e) des feux** (branche `light-rework`) : l'étape (a) touche `pin_reg.h`, `pin_reg.cpp` et `pin_struct.h`, mais seulement dans leurs commentaires (`PinRegMaxEntry` devient `controller::kPinCount`). `DriverPort`, `PortExpander` et `port_provider` ne changent pas.

---

## 7. L'étape (b) : les règles des ports (2026-12-30)

Écrites selon ia-guidelines §3.7, d'après les décisions du propriétaire du 2026-12-30. (b) se fait maintenant, sans attendre la PCA9685 (propriétaire : la carte arrive à la fin de ses vacances) : c'est l'étape (e) des feux qui se posera sur le port générique (Rb9).

**Rb1 — Un port est un connecteur, décrit une fois, de façon générique.** Une structure `BoardPort` : son nom sérigraphié, ce que son signal sait faire (Rb2), la nature de ce signal (Rb3), et un pointeur vers l'électronique de la carte qui pilote ce connecteur : un pont en H, les broches directes du contrôleur, ou un canal d'expandeur. Le device, ce qu'on branche sur le connecteur, est de l'autre côté : c'est lui qui pointe vers le port (Rb4). Une seule table de ports par carte, indexée par un enum de la carte ; elle remplace `drvPortArray` et `srvPortArray`.
- **L'électronique derrière le port est typée** (propriétaire : le type est connu, le traitement se personnalise) : un `std::variant` de pointeurs vers une structure par sorte. Pour (b) :
  - `DcDrvPins`, une sortie de driver DC (révisé le 2026-12-31, voir « Décidé en codant ») : sa broche de commande, et ses autres broches, propres ou prises dans une instance commune ;
  - `DirectPins`, de 1 à 4 broches directes du contrôleur, dans l'ordre du connecteur (le principe des JST PH à 2, 3 ou 4 broches) : le signal d'un port servo (une broche), une UART (TX, RX), un I2C (SDA, SCL). Plus de 4 broches : à voir plus tard (propriétaire) ;
  - un canal d'expandeur, `PortExpander` tel quel : il remplace `std::optional<PortExpander>`.
- **Pas de `std::optional` « au cas où »** (propriétaire) : chaque sorte n'a que ses vrais champs. Un champ n'est facultatif que si le matériel lui-même peut ne pas l'avoir.

*Exemple* : `{ .infoName = "M-1A", .caps = TWO_WAY_PWM | ONE_WAY_PWM | ON_OFF, .signalPower = POWER, .hw = &drvM1A }`, où `drvM1A` est un `DcDrvPins` (GPIO32, les broches communes du groupe A).

**Rb2 — `PortCap` est un masque de ce que le signal du port sait faire, pour toutes les familles.** Il passe sur 16 bits et garde ses valeurs : `TWO_WAY_PWM`, `ONE_WAY_PWM`, `ON_OFF`, `SERVO_SIG`. Il gagne les entrées : `DIGITAL_IN`, `PULSE_IN` (une voie de récepteur RC), `ANALOG_IN` ; et les bus : `UART`, `I2C` (plus tard `SPI`, `CAN`, `ONE_WIRE`, quand un device les demandera). C'est l'électronique de la carte qui les fixe : une sortie bufferisée ne lit rien. Le contrôle contre la ligne de la broche vient à l'étape (d).

*Exemples* : SRV-1A offre `SERVO_SIG | ONE_WAY_PWM | ON_OFF | DIGITAL_IN | PULSE_IN` ; M-1A n'offre aucune entrée ; COM/GPIO (GPIO18, GPIO13) offre `UART | I2C | ON_OFF | DIGITAL_IN`.

**Rb3 — Le signal d'un port a une nature électrique, `LOGIC` ou `POWER`** (propriétaire).
- **`LOGIC`** : le signal est au niveau du contrôleur, quelques mA, sans charge (le signal d'un port servo, une entrée).
- **`POWER`** : le signal porte lui-même la charge, à la tension d'alimentation et au courant de la charge (une sortie de pont en H, un MOSFET).
- **Une nature par port, par construction** : un champ `signalPower` (de type `SignalPower`), pas deux bits. Le device demande la sienne par `inputPower`. Propriétaire : pas `level`, qui fait penser à un état haut ou bas.
- **L'alimentation du connecteur n'est pas décrite** (propriétaire, 2026-12-30 ; d'abord écrite ici, puis retirée) : ce qu'un connecteur porte à côté de son signal (un rail, une masse) n'a pas de valeur pour le firmware. Quelle tension ? Un ESC avec BEC pousse même du courant sur le fil rouge. Le décrire imposerait une norme de connecteur au projet, un frein à sa diffusion. Le propriétaire normera les connecteurs de ses propres cartes (une proposition, dans la doc), et laissera les autres cartes libres.
- **Une sortie `POWER` ne remplace pas une sortie `LOGIC`** : elle monte à la tension du moteur, qui peut détruire une entrée logique.

- **La nature dit ce qu'est électriquement le signal, la capacité ce qu'il transporte** (question du propriétaire, le 1-Wire) : un 1-Wire en alimentation parasite reste `LOGIC` (le capteur puise quelques mA sur sa ligne de données ; un pull-up fort serait une sorte d'électronique de plus derrière le port) ; des données sur un rail d'alimentation (le DCC) sont `POWER`, la capacité dit le protocole.

*Exemples* : M-1A est `POWER` ; SRV-1A est `LOGIC`.

**Rb4 — Un device désigne un port et demande ce qu'il lui faut.** `DcDevice` et `SrvDevice` pointent vers un `BoardPort` (champ `port`, à la place de `drvPort` et `srvPort`) ; un port de communication (`ComPortCfg`) aussi, au lieu de porter ses broches, et le transport (l'UART, son débit) reste à `ComPort`. Le device demande :
- une capacité (sa `DcDrvSignal`, par `portCapOf()` ; `SERVO_SIG` pour un servo) ;
- la nature de son entrée, `inputPower` (propriétaire : pas `inputLevel`, qui fait penser à un état haut ou bas) : `POWER` par défaut pour un `DcDevice` (son entrée prend le courant de la charge : un moteur, une lampe, une bobine de relais nue), `LOGIC` pour un `SrvDevice` ; un `DcDevice` peut demander `LOGIC` (une entrée logique : un module relais, un ESC).

**Rb5 — Le boot vérifie l'accord, et la sorte de l'électronique choisit le traitement.**
- Refus, avec le device et le port nommés : une capacité que le port n'offre pas ; un device `LOGIC` sur un port `POWER` (la tension) ; un device `POWER` sur un port `LOGIC` (le courant) ; une sorte d'électronique qui ne sait pas servir le device.
- Les accords servis en (b) : un `DcDevice` sur un `DcDrvPins` (DcMotorCore, comme aujourd'hui) ; un `DcDevice` `ON_OFF` ou `ONE_WAY_PWM` sur des `DirectPins` (une sortie directe) ; un `DcDevice` sur un `PortExpander` (le fournisseur) ; un `SrvDevice` sur des `DirectPins` ; une UART sur des `DirectPins` à deux broches.
- Le contrôle est une fonction pure (`board_port_problem(device, port)` ou proche), qui étend `dc_dev_problem()` : testable sans matériel.
- **Le contrôle reste au boot** (propriétaire) : celui d'aujourd'hui, étendu à ces accords. Il migrera au builder quand on l'implémentera, avec la question d'une config modifiée en marche.
- La forme du refus (un log, puis la santé) est celle de l'étape (c) ; (b) garde le comportement actuel d'un device refusé.

*Exemple* : le relais du POWER_SW, un module relais, est un `DcDevice` `ON_OFF` `LOGIC` sur SRV-1A, avec le rail ; le même relais sur M-1A est refusé (un device `LOGIC` sur un port `POWER`).

**Rb6 — Les broches s'écrivent par le nom du contrôleur** (R11). Des constantes `controller::GPIO0` à `controller::GPIO39`, écrites pour la famille dans `esp32.h`, sans constante pour une broche qui n'existe pas. `test_controller` vérifie que chaque nom donne le bon numéro. Les cartes écrivent `GPIO32`, plus jamais `32`.

**Rb7 — Pas de ports logiques** (`DC_OUT_3`, WIP Master §3 bis) pour l'instant (propriétaire : on tente comme ça). L'`envCfg` existe une fois par instance de carte, et cite l'enum des ports de sa carte.

**Rb8 — Chaque structure va avec son module** (propriétaire : `include/` se vide de ses structures, sauf les cas très génériques) :
- `BoardPort`, `PortCap`, la nature : un fichier du cœur, `core/system/hw/board_port.h` ;
- `DcDrvPins` en tête de `drv_dev.h`, `DirectPins` avec `board_port.h` (elle sert plusieurs familles), `PortExpander` avec `port_provider` ;
- `DcDevice` et `SrvDevice`, touchés par (b), quittent `include/struct/machines_struct.h` pour les en-têtes de leurs modules ;
- `DriverPort` et `ServoPort` disparaissent ; `Board` reste à sa place (générique) et pointe vers la table des ports.

**La sous-étape 4 de (b), les ports de communication** (propriétaire, 2026-12-31) :
- **Les couches** (propriétaire : presque le modèle OSI) : le connecteur (`BoardPort` : ses broches, ses capacités, sa nature), son usage comme port de communication (`ComPortCfg` : le type, le numéro d'UART, le plafond de la ligne), une extrémité de lien (`ComDevMap`), le lien (`ComDev`), le transport en marche (`ComPort`). Chaque couche ne dit qu'une chose.
- **`ComPortCfg` pointe vers son connecteur** (`port`), et `UartPortCfg` perd ses broches : TX est la première des `DirectPins` du connecteur, RX la seconde.
- **Trois sortes d'USB** (propriétaire) : natif (le contrôleur parle USB : pas sur l'ESP32 classique), par un convertisseur série (un pont USB-série sur un UART : le connecteur de la devboard, sur l'UART0), et l'UART nu. `PortCap` gagne `USB_SERIAL` ; un lien sur un port `USB_SERIAL` reste un lien UART pour le firmware. L'USB natif sera un autre type de `ComPortCfg`, le jour où une carte l'aura.
- **Deux plafonds de débit, chacun sa responsabilité** (propriétaire) : celui du contrôleur, `controller::kUartMaxBaud` (`SOC_UART_BITRATE_MAX`, 5 Mbit/s), et celui de la ligne, `UartPortCfg::lineMaxBaud` (un convertisseur USB-série, un adaptateur de niveau). Un lien est refusé au-dessus de l'un ou de l'autre, et le refus nomme celui qui bloque.
- **Le contrôle de port** (`com_port_problem()`, fonction pure de `com_port.h`), dans la validation du lien : le connecteur offre `UART` ou `USB_SERIAL`, il est `LOGIC`, il porte des `DirectPins` (une broche pour une extrémité qui émet, deux pour une qui reçoit). Un port de type `NONE` passe le contrôle et n'échoue qu'à l'ouverture, comme avant.
- **`comPorts[]` appartient à la carte** : il quitte l'`envCfg` du Volvo pour `ESP32_8M_6S.cpp`, indexé par `ComPortId` (`COM_PORT_USB`, `COM_PORT_EXT`). `comLinks[]`, le câblage des liens du nœud, reste dans l'`envCfg`. `TxdExtPin`, `RxdExtPin`, `kComPortExt` et `comPortsCount` disparaissent.
- **`PortCap` passe en 32 bits** : un bit par capacité, un port en offre plusieurs à la fois ; 10 bits pris sur 32. Au-delà, 64 bits ou un masque par groupe.
- **Le banc, la télécommande et les suites de liens** déclarent leur petit connecteur, sur les mêmes broches qu'avant (le banc : GPIO17 et GPIO16 ; les suites : 18 et 19, reliées par le cavalier).
- **Un connecteur à plusieurs usages** (COM/GPIO : `UART | I2C | ON_OFF | DIGITAL_IN`) : un lien et un device pourraient le réclamer tous les deux. Le registre des broches le voit au boot ; « un connecteur, un seul usage » est la règle de (c), et le builder le verra plus tôt. Les deux contrôles restent (propriétaire).
- **L'I2C, plus tard** (propriétaire) : un usage franc, déclaré à l'init par un flag dans l'`envCfg`. Soit un bus classique, dont les requêtes sont gérées par le module du device branché (un expandeur) ; soit un lien ComBus sur I2C, qui serait un module de lien à part entière, pour qu'un port n'ait jamais un double rôle.

**Au ménage (e), à faire** (propriétaire, 2026-12-31) : revoir chaque champ non utilisé des devices (listés au §7, sous-étape 3b) pour l'implémenter ou le supprimer.

**Rb9 — Ce qui reste hors de (b)** : la réservation des broches des ports, et la priorité (c) : (b) décrit les connecteurs, bus compris, mais ne change pas qui réclame quoi ; le connecteur USB, un port de la devboard (le pont USB-série sur l'UART0), que la carte réservera en (c) ; les mesures de batterie et les switches ; la priorité et la forme du refus (c) ; le contrôle des broches contre le contrôleur (d) ; `SerialExt`, `esc_init`, `PinDesc` (e). Le modèle POWER_SW (commenté dans l'`envCfg`) prend la nouvelle forme. La PCA9685 de `light-rework` se posera en `PortExpander` : `DriverPort` et le champ `expander` disparaissent, à noter au WIP Light rework.

**Rb10 — Le firmware ne change pas de comportement, et les nouveaux contrôles sont prouvés.**
- Comme R10 : pytest inchangé, les 10 envs compilent, les suites Unity passent, et le firmware du Volvo flashé sur la carte de test boote avec ses 8 drivers sur les mêmes broches.
- Une suite de test pour le contrôle de Rb5, sans cavalier : chaque refus et chaque accord, et un mutant pour chacun.

**Décidé en codant (b)** (propriétaire, 2026-12-30) :
- l'alimentation d'un connecteur a d'abord été un booléen du port (`hasPowerSource`, demandé par `needsPowerSource`), pas une structure de rail : la mesure du rail appartient à la mesure de batterie, et le `sensePin` de `ServoPort` était écrit, jamais lu ;
- puis le booléen a été **retiré** (sous-étape 3) : l'alimentation du connecteur n'est pas décrite (Rb3) ;
- les lignes partagées d'un groupe de ponts ont d'abord été une structure `BridgeControl`, vers laquelle pointait une `BridgeOut`. Puis (2026-12-31) les deux ont fusionné en **`DcDrvPins`** : un seul type par sorte de device, qui sert deux fois. Une sortie remplit ses broches propres (`ctrlPin`, obligatoire : le PWM, ou la sortie d'un `ON_OFF`) et pointe vers une instance commune (`common`) qui remplit ses champs vides : les broches d'un groupe, ou d'un driver seul. La sortie gagne toujours ; un seul niveau ; la fusion se fait à la lecture (`dc_drv_pins_resolved()`), la table reste en flash. C'est le principe du mode clone des devices. Le rôle de `dirPin` et `enPin` dépend du mode du driver (vitesse et direction, ou phase et enable) : ce mode reste implicite, à rendre explicite plus tard (`DcDrvModel`, ou le câblage de la carte).

**Pour l'étape (e) des feux** (branche `light-rework`) : la sous-étape 2 de (b) déplace `PortCap` de `machines_defs.h` vers `core/system/hw/board_port.h` (mêmes bits, 16 bits au lieu de 8), et `DriverPort::caps` passe en `uint16_t`. `PortExpander` et `port_provider` ne changent pas.

**La sous-étape 3 de (b), la migration** (2026-12-30) :
- **`DriverPort` et `ServoPort` disparaissent.** Un device pointe vers son port (`DcDevice::port`, `SrvDevice::port`, `const BoardPort*`). `DcDevice` gagne, à la fin de sa structure, `inputPower`, la nature de son entrée (`POWER` par défaut) ; un servo demande toujours `SERVO_SIG`, en `LOGIC`.
- **Un ESC à signal servo** est un `DcDevice` à entrée `LOGIC` ; sa puissance vient de sa propre prise, hors de la carte. Sur des `DirectPins`, `SERVO_SIG_NEUTRAL_CENTER` reste refusé tant qu'`esc_dev` n'est pas repris (le ménage, (e)). La table de l'`ESP32_8M_6S` : `boardPorts[]`, indexée par `BoardPortId` (`PORT_M_1A`…, `PORT_SRV_1A`…), deux instances communes `DcDrvPins` (A et B), tout en `GPIOn`.
- **Pour l'étape (e) des feux** (branche `light-rework`) : le champ `expander` disparaît avec `DriverPort`. Un port d'expandeur est un `BoardPort` dont `hw` est un `PortExpander` ; `PortExpander` et `port_provider` gardent leur forme.
- **Un `ON_OFF` sur un `DcDrvPins`** reste une sortie nue sur la broche de commande du pont, comme avant. **Cible** (propriétaire) : à terme, il passera par le pont lui-même, un PWM à 0 ou à 100 %.
- **Constaté** : `esc_dev.cpp` n'est compilé dans aucun env (`ESC_OUTPUT_ENABLED` n'est défini nulle part) et cite encore `drvPort` ; il part au ménage (e). La structure `Board` (`boardCfg`) n'est lue nulle part : mise à jour, son sort reste au ménage.
- **3b, le rangement** (propriétaire, 2026-12-31) : `DcDevice` et `SrvDevice` quittent `include/struct/machines_struct.h` pour `core/system/hw/dev/dc_device.h` et `srv_device.h` (Rb8). Leurs réglages propres vont dans une sous-structure : `DcPwmCfg` (champ `pwmCfg`, facultatif : la fréquence et les limites de vitesse ; refusé au boot sur un `ON_OFF`, hérité en entier par un clone) et `SrvCfg` (champ `srvCfg` : le signal, la mécanique, les limites).
- **Les champs non utilisés** : un champ qu'aucun code ne lit est gardé en commentaire, à sa place (`SrvDevice` : `type`, `usage`, `parentID` ; `SrvCfg` : `isInverted`, `maxSpeed`, `maxAccel`). Ils sont là pour imposer une limite matérielle (la sécurité), pas encore implémentée. `maxFwSpeed` et `maxBackSpeed` (`DcPwmCfg`, `EnvCfg`) restent actifs, lus par le tableau de bord seulement, marqués « à évaluer au traitement matériel ».
- **À retravailler** (propriétaire, 2026-12-31) : les structures `DcDevice` et `SrvDevice` restent touffues (des champs de thèmes mêlés, un ordre dicté par l'historique des initialiseurs). Leur refonte : la direction ci-dessous.

**La refonte de `DcDevice` et `SrvDevice` : la direction** (propriétaire, 2026-12-31) :
- **Constaté au code** : le mode clone fait deux choses, copier les champs vides du parent et partager son timer LEDC (les 6 moteurs du Volvo sur un seul) ; `polInv` a deux sens (le sens de rotation d'un moteur, l'état actif bas d'un `ON_OFF`) et sa valeur change d'une roue à l'autre ; `usage` n'est lu que par le tableau de bord.
- **Le device d'un côté, sa config de l'autre.** Le device dit ce qui est câblé ; sa config (`DcCfg`) dit ce qu'il fait : sa sorte de signal, ses réglages, sa politique de run level. Plusieurs devices pointent vers la même instance de config, et partagent alors leur timer. Plus de `parentID`, plus d'`applyParentConfig()`, plus de « parent introuvable » : une config manquante est une erreur de compilation. `SrvDevice` suit la même forme (`const SrvCfg* cfg`, partageable entre servos identiques).
- **Le canal** : un seul champ, `DevChannel` (`std::variant<AnalogComBusID, DigitalComBusID>`), toujours présent, propre au device (la benne reprend la config de la direction mais lit `DUMP_BUS`). Sans héritage, plus besoin de marqueur pour un canal hérité. Deux accesseurs (`dev_analog_channel()`, `dev_digital_channel()`) gardent les lectures simples.
- **La sorte de config est le signal** : un variant `DcTwoWayCfg` (`pwmFreq`, `maxFwSpeed`, `maxBackSpeed`), `DcOneWayCfg` (`pwmFreq`), `DcOnOffCfg`, plus tard `DcServoSigCfg` (l'ESC, les réglages de `esc_calibrate()`). Le champ `signal` disparaît ; la capacité demandée au port se déduit de la sorte.
- **Les propriétés** : `type` et `usage` dans une structure de ce que le device est (`DcDevProps`) ; plus tard son rôle sonore, son rôle lumineux, un budget de courant.
- **Deux inversions, chacune à sa couche** (propriétaire, même principe que les deux plafonds de débit) : l'inversion électrique du port (`BoardPort::invertedLevel` : l'électronique de la carte inverse le niveau, quoi qu'on branche) et l'inversion du device (`inverted` : un moteur de roue sur le train droit, un module relais actif bas). L'inversion effective est leur ou exclusif. `polInv` disparaît.
- **`inputPower` et `inverted` vont dans les propriétés** (propriétaire, 2026-12-31) : c'est ce que le device est, la nature de son entrée et son montage, pas du câblage. `inputPower` ne se déduit pas du type seul : un moteur derrière un ESC a une entrée `LOGIC`, un `SOLENOID` est une bobine nue ou un module relais, une `LIGHT` une lampe ou une LED de témoin. `POWER` par défaut.
- **La forme, dans cet ordre** : l'identité (`ID`, `infoName`), le canal (juste après, propriétaire : « ce device, commandé par ce bus »), les propriétés (`props` : `type`, `usage`, `inputPower`, `inverted`), le port, la config (`cfg`). Six champs, chacun d'un seul thème. `signal` et `inputPower` ne vont pas dans `BoardPort` : le port est un fait de la carte, partagé par tout ce qu'on y branche.
- **`SrvDevice` suit la même forme, en parallèle** (propriétaire) : `ID`, `infoName`, `channel`, `props` (`type`, `usage`, `inverted` ; un servo est toujours `LOGIC`), `port`, `cfg` (`const SrvCfg*`, partageable entre servos identiques). Ses champs non lus restent en commentaire.
- **En sous-étapes, une preuve à chaque fois** : le canal, les propriétés, l'inversion électrique du port, la config partagée, la config en variant. `esc_dev`, compilé nulle part, reste au ménage (e).
- **Sous-étape 1, le canal** : `DevChannel` (`dev/dev_channel.h`) = `std::variant<UnsetComBusID, AnalogComBusID, DigitalComBusID>`, juste après `infoName`, pour `DcDevice` et `SrvDevice`. Tant que le mode clone existe, `UnsetComBusID` (nommé, propriétaire : pas un `monostate` muet) veut dire « pris du parent » ; ensuite, un device sans canal est refusé. Un servo sur un canal numérique est refusé pour l'instant. `SigDevice` garde ses deux champs.
- **Sous-étape 2, les propriétés** : `DcDevProps` (`dc_device.h`) = `type` (ex `DevType`), `usage`, `inputPower`, `inverted` (ex `polInv`, mêmes deux sens jusqu'à la sous-étape 3), dans le champ `props`, entre le canal et le port. Le comportement ne change pas : un clone reprend toujours `type` et `usage` de son parent, jamais `inputPower` ni `inverted`. `type` et `usage` sont gardés pour le son, qui les lira (propriétaire, 2026-12-31) ; marqués comme tels dans `dc_device.h`. L'héritage par un clone n'a pas de témoin (ni test, ni ligne de boot) : laissé tel quel, il disparaît avec le mode clone (sous-étape 4). `SrvDevice` : ses propriétés restent en commentaire, à la même place (`type`, `usage`, et `inverted`, ex `SrvCfg::isInverted`). Le tableau de bord affiche « Inverted » au lieu de « PolInv ».
- **Sous-étape 3, les deux inversions** : `BoardPort::invertedLevel` (`false` par défaut ; aucun port de l'ESP32_8M_6S ne l'est). L'inversion appliquée est `dc_dev_inverted()` (`dc_device.h`) : `props.inverted` ou exclusif `invertedLevel`, un device sans port n'a que la sienne. Elle remplace toutes les lectures de `props.inverted` : le sens d'un moteur, l'actif bas d'un `ON_OFF` (natif : repos à l'init et écriture ; expandeur : 100 − x), le tableau de bord (l'inversion effective).
- **Un `PWM_ONE_WAY` inversé est refusé au boot** (propriétaire, 2026-12-31, choix A : « on regardera plus loin si le cas se présente ») : « an inverted level is not handled yet ». Inverser le niveau seul ne suffit pas : à l'arrêt, son PWM à 0, il serait allumé à fond. Pistes écartées pour l'instant : 100 − x dans `dc_backend` avec l'arrêt et le repos repris, ou l'inversion de la sortie dans la matrice GPIO du contrôleur (tous les chemins justes d'un coup, mais propre au contrôleur).
- **Sous-étape 4, la config partagée** : `DcCfg` (`dc_device.h`) = `signal`, `pwmCfg`, `policy`. Le device la désigne par une référence (`const DcCfg& cfg`, dernier champ) : un device sans config ne compile pas, et un tableau dimensionné par son enum, à qui il manque une entrée, non plus. `SrvDevice` de même (`const SrvCfg& cfg`, ex `srvCfg`). `parentID`, `applyParentConfig()`, « parent not found » (et son `while (1)`) et la branche clone de l'attache disparaissent. Un device sans canal (`UnsetComBusID`) est refusé, sans exception.
- **Le timer partagé** : constaté au code, le broker PWM partage déjà un timer entre les devices d'une même fréquence (`Esp32PwmBroker::allocateTimer`, étape 1) ; le `useTimer()` du mode clone n'y ajoutait rien. Une config partagée a une seule fréquence, donc un seul timer, sans code.
- **Le Volvo** : deux configs, `kActuatorCfg` (direction, benne) et `kWheelCfg` (les six roues), au même contenu ; chaque device écrit son canal et ses propriétés. La benne héritait le `type` et l'`usage` de la direction (`DC_MOTOR`, `STEER_MOTOR`) : elle passe en `DC_ACTUATOR` et `HYD_LINEAR` (propriétaire, 2026-12-31 ; même politique de run level, celle d'un moteur). Le tableau de bord affiche « Config : shared with #… » à la place de « Parent ».
- **Sous-étape 5, la config en variant** : `DcCfg` = `std::variant<DcUnsetSignal, DcTwoWayCfg, DcOneWayCfg, DcOnOffCfg, DcServoSigCfg>` (`dc_device.h`) ; la sorte est le signal. `DcTwoWayCfg` : `pwmFreq`, `maxFwSpeed`, `maxBackSpeed` ; `DcOneWayCfg` : `pwmFreq` ; `DcOnOffCfg` et `DcServoSigCfg` : rien. La capacité demandée au port se déduit de la sorte (`dc_cfg_port_cap()`), la fréquence aussi (`dc_cfg_pwm_freq()`). `DcPwmCfg`, l'enum `DcDrvSignal` et `portCapOf()` disparaissent ; le refus « an on/off device has no PWM settings » aussi : impossible par construction.
- **Une sorte non écrite** (propriétaire, 2026-12-31) : `DcUnsetSignal`, en tête du variant (sinon `std::variant` prend sa première sorte en silence), refusé au boot (« no signal »). **À refuser aussi par le builder** (ordre 8).
- **L'ESC sur signal servo** (propriétaire) : gardé (`DcServoSigCfg`), avec une erreur temporaire au boot (« an ESC on a servo signal is not handled yet »), **et au builder** (ordre 8), jusqu'à la reprise d'`esc_dev` (ménage (e)).
- **La politique de run level passe dans les propriétés** (propriétaire, 2026-12-31 : « props, avec un default par type, overwritable si besoin ») : `props.policy`, `nullptr` par défaut, la politique du type (`LIGHT` : `kHwLightPolicy`, tout autre : `kHwMotorPolicy`). Elle dit quand le device agit, pas son signal : deux devices sur une même config peuvent en avoir deux. `DcCfg` ne portant plus que le signal, il devient le variant lui-même.
- **Deux renommages** (propriétaire, 2026-12-31) : `DcDevProps` / `props` deviennent **`DcDevSpec` / `spec`** (« props » fait penser au savon) ; `HwRunLevelPolicy` devient **`HwModeForState`** (« policy » gênait ; l'état est le run level de la machine), avec `kHwMotorModeForState`, `kHwLightModeForState`, `kHwAlwaysModeForState`, `hw_dc_mode_for_state()`, `hw_dc_mode_for_state_of()` et le champ `spec.modeForState`. Les notes plus haut gardent les anciens noms, ceux du moment.
- **Constaté** : `core/system/hw/drv.h` n'est inclus nulle part (un doublon ancien de `drv_dev.h`, qui cite encore `applyParentConfig`) : au ménage (e).
- **À mettre à jour au merge de la branche** (propriétaire, 2026-12-31 ; déjà périmés avant la refonte : `drvPort`, `pwmFreq`) : les exemples de config de `doc/developement/conventions/coding_configs.md` et `layout.md`, et le README des feux (`digitalChannel`, `polInv`).
- **Le canal unique** (`std::variant` d'`AnalogComBusID` et de `DigitalComBusID`, le `DevChannel` du WIP Master §3 bis) : décision reportée par le propriétaire au rangement des structures. La charge est à évaluer : environ 70 lectures dans 8 fichiers, et `SigDevice` a les deux mêmes champs.
- **Question ouverte, l'expandeur branché sur un port I2C** (propriétaire, 2026-12-31). Un expandeur décrit dans la table d'une carte en fait partie, comme s'il y était soudé. Un module expandeur branché sur un port I2C est une carte à part : il a sa propre table de ports, il dit sur quel port de la carte il est branché (un port qui offre `I2C`), et le boot le vérifie. À concevoir en (c) ou avec la carte son (f).

---

## 8. L'étape (c) : le boot en deux stades, le contrôle avant toute init, l'arrêt net (2027-01-01)

Écrites selon ia-guidelines §3.7, d'après les décisions du propriétaire du 2026-12-31 et du 2027-01-01. Le §5 prévoyait pour (c) la priorité déclarée et un refus remonté à la santé. Discuté, le refus remonté est remplacé par l'arrêt net : **une erreur de config est une erreur du firmware, pas une panne** (propriétaire : « une erreur est une erreur, et la machine ne doit PAS démarrer au-delà »).

**Le chemin de la discussion** (pour ne pas le refaire). D'abord choisis : un canal `HW_FAULT` qui tient la machine en `IDLE` (A1), la réservation des ports dans le registre des broches (B1), le lien refusé qui bloque aussi. Puis écartés : `HW_FAULT` en faute soft (une config fausse ne se lève que par un reflashage, « soft » laisserait croire qu'on repart), une troisième sévérité `FAILSAFE_BOOT` (« ça commence à faire beaucoup »), `IDLE` même (une config fausse n'y arrive pas), un canal ComBus pour l'alerte (le ComBus et `loop()` viendraient trop tard). Reste de B1 : la réservation des ports, écartée ensuite pour la forme courte (Rc5).

**Rc1 — Le boot en deux stades** (propriétaire, 2027-01-01).
- **L'early stage : le fixe**, le matériel « bas niveau », tout ce qui ne changera pas en cours de fonctionnement (les broches de la carte, ses ports, les tables). Une fois, au début de `setup()`, dans l'ordre :
  1. le port de debug ;
  2. l'indicateur d'erreur de la carte (Rc2), s'il en a un ;
  3. le contrôle de toutes les tables (Rc3) ;
  4. un refus : l'arrêt net (Rc4) ; sinon, l'indicateur rendu (Rc2), puis le boot normal (un conflit de broches à l'init : l'arrêt net, Rc5).

  Rien d'autre n'est initialisé avant la fin du contrôle : ni le registre des broches, ni les drivers, ni le ComBus, ni les liens, ni les services.
- **L'extended boot : le dynamique**, ce qui peut changer en marche : les ports d'extension (branchés à chaud), le broker PWM, les expandeurs. Il a sa phase d'init, au boot ou en fonctionnement (un branchement à chaud la rejoue). Un refus y est une panne, jamais une erreur de config (Rc6).
- **Aujourd'hui**, `dcDriverInit` fait les deux : réclamer les broches (fixe) et attacher le PWM par le broker (dynamique). Pour (c), la fonction n'est pas découpée : ses refus sont classés (le registre : erreur de config ; le broker : panne). Le découpage viendra avec le premier port branché à chaud.

**Rc2 — L'indicateur d'erreur appartient à la carte** (propriétaire) : une LED ou un buzzer, soudés ou branchés sur un de ses connecteurs, déclarés dans le fichier de la carte (`boards/…`), avec leur niveau actif.
- **Piloté en direct, en early boot** : une sortie simple (`pinMode`, `digitalWrite`), sans ComBus, sans device, sans driver, sans run level. Pas d'exception : l'indicateur s'initialise dans le pré-boot, avant le contrôle.
- **Facultatif** : une carte sans indicateur n'a que son port de debug. L'`ESP32_8M_6S` prend la LED de sa devboard, sur GPIO2, la broche de commande de M-4B (propriétaire, 2027-01-01) : rendue après l'early stage, M-4B la reprend. La déclaration, en clair, une broche (sous-étape 3).
- **Son port est rendu après l'early stage** (propriétaire) : réservé pendant l'early stage, libéré quand il réussit. Un device de la machine peut ensuite le reprendre (un device qui lit `FIRMWARE_ALERT` pour une erreur en marche, ou un autre usage). L'indicateur ne compte donc pas dans « un connecteur, un seul usage » (Rc3) : il n'existe qu'avant le boot normal.
- **Il est contrôlé le premier** : une broche qui ne sort pas, ou hors du contrôleur, et l'arrêt net se fait sans indicateur, avec le refus au log.
- **`FIRMWARE_ALERT`**, un canal pour une erreur du firmware découverte en marche, lu par l'indicateur : possible plus tard, pas pour (c).

**Rc3 — Le contrôle des tables, avant toute init** : des fonctions pures, sur les tables seules, qui rassemblent **tous** les refus (une seule lecture du log suffit à tout corriger) :
- la table des ports de la carte : une broche dans un seul port ; seules les broches d'une instance commune `DcDrvPins` (EN, SLP, FLT, BRK d'un groupe de ponts) sont partagées ;
- **un connecteur, un seul usage** : les devices DC, les servos, les ports de com des liens ; deux usagers sur un même port, un refus qui les nomme ;
- chaque device DC (`dc_dev_problem`), chaque servo (`srv_dev_problem`), chaque lien (`com_port_problem`, les deux plafonds de débit), l'index contre l'ID de chaque table ;
- ce qui ne se sait qu'à l'init n'en fait pas partie (Rc6) : « its expander is not registered » en sort.

**Rc4 — L'arrêt net, en early stage seulement.** `setup()` ne rend jamais la main, `loop()` n'est jamais atteint. La boucle d'arrêt :
- fait battre l'indicateur sur un rythme fixe, reconnaissable (trois éclats, une pause) ;
- réaffiche la liste des refus toutes les quelques secondes (un moniteur branché après coup la voit) ;
- laisse tourner le système (un `delay()` à chaque tour) : pas de redémarrage en boucle par le watchdog ;
- ne touche à aucune autre sortie : elles restent à leur état de reset (en entrée, haute impédance). Les ponts doivent avoir leurs rappels : à vérifier sur chaque carte.

Les `while (true)` muets disparaissent (`pin_reg.cpp`, le registre plein, un conflit critique) : un refus passe par l'arrêt net, avec son texte. La carte atteint `INIT COMPLETE` seulement si tout est accepté.

**Rc5 — Un conflit de broches à l'init : l'arrêt net** (propriétaire, 2027-01-02, la forme courte). Le pin claim reste tel quel (le premier qui réclame garde la broche) ; les devices et les liens réclament en `critical` : un conflit à l'init est un bug (le contrôle de l'early stage a vu les ports et leurs usagers), il passe par l'arrêt net. Écartée : la réservation de toutes les broches des ports en fin d'early stage (chaque usager réclamant par son port, d'après le reste de B1) : avec le contrôle en place, elle ne détectait rien de plus, pour une centaine de lignes dans `pin_reg`. Elle pourra revenir avec le premier port branché à chaud, si l'extended boot en a besoin.

**Rc6 — L'extended boot : ce qui n'est pas une erreur de config.** Une panne découverte à l'init du dynamique ou en marche : un expandeur qui ne répond pas, le broker PWM à court de canaux, une puce absente, un port d'extension débranché. Pour (c), le comportement actuel reste (le device sauté, un log). Plus tard, un module de santé matérielle (nom à trancher : `hw_health` proposé, `hw_safety` écarté par le propriétaire) branchera ces pannes au failsafe, chacune à sa sévérité (soft ou hard : certaines seront soft, d'autres hard), et publiera la santé du matériel du nœud (`HW_FAULT`, comme `LIGHT_FAULT`).

**Rc7 — Un seul code de contrôle, au build et au boot** (propriétaire, 2027-01-01, option A). Le contrôle est écrit une fois, en C++, en fonctions pures (`cfg_check`) ; le builder (ordre 8) le compilera pour le PC (un env `native`) et l'exécutera sur les tables qu'il produit. Pas de second contrôle en Python. Le contrôle au boot reste utile pour une config qui ne sort pas du builder (écrite à la main, les tests, un banc), un builder en défaut, une config changée sans rebuild.
- **Un flag le désactive au boot**, pour gagner de la place sur le contrôleur si besoin (`NO_BOOT_CFG_CHECK`, nom proposé) ; par défaut, il tourne.
- **Jusqu'au builder** (propriétaire, 2027-01-01) : aucun builder ne produit encore les tables matérielles (ordre 8), toutes sont écrites à la main ; le contrôle reste donc au boot. Quand le builder couvrira le matériel, `NO_BOOT_CFG_CHECK` deviendra le défaut : le firmware ne gardera que l'arrêt net et le registre des broches.
- **Le contrôle runtime** (un device branché à chaud, l'extended boot) est exécuté dans `loop()`, et s'appuie sur la réclamation des broches (Rc5) : c'est la place du registre après l'early stage.

**Rc8 — La preuve.**
- Les fonctions du contrôle, en Unity, un mutant par règle.
- Un mutant flashé : une config refusée (un device sans canal, comme M4 ; deux usagers sur un port) donne l'arrêt net, la liste des refus répétée, pas d'`INIT COMPLETE`, pas de redémarrage.
- L'indicateur, sur une carte de test qui en déclare un (une LED de test sur une broche libre), au rythme de l'arrêt ; rendu après l'early stage (un device le reprend au boot normal).
- Le Volvo normal boote comme avant.
- Les 10 envs compilent, les suites Unity passent.

**En sous-étapes, une preuve à chaque fois** : 1 le contrôle de la table des ports et « un connecteur, un seul usage » (fonctions pures) ; 2 l'early stage et l'arrêt net (le contrôle de toutes les tables, la boucle, les `while (true)` retirés, les refus de `dcDriverInit` classés) ; 3 l'indicateur d'erreur de la carte, rendu après l'early stage ; 4 un conflit de broches en arrêt net (Rc5).

**Sous-étape 1, le contrôle des tables** (`core/system/hw/check/cfg_check.h`) : `cfg_check_board_ports()` et `cfg_check_port_users()`, des fonctions pures qui rapportent chaque problème par un rappel (`CfgReport`, `CfgProblem` : le problème, les deux parties, le port partagé, la broche) et en rendent le nombre.
- **Une broche dans un seul port**, avec une nuance tirée de l'`ESP32_8M_6S` : ses deux groupes de ponts partagent EN, SLP et FLT par deux instances communes distinctes. La règle est donc celle du registre des broches : une ligne (dir, en, brk, slp, flt) peut revenir dans plusieurs ports, toujours avec le même rôle ; la broche de commande et les broches directes sont propres à leur port. Refus : une broche dans deux ports, une ligne partagée avec deux rôles, une broche deux fois dans un port, un canal d'expandeur dans deux ports.
- **Un connecteur, un seul usage** : deux usagers sur un port, quels qu'ils soient, refusés ; trois usagers, un refus par paire. Conséquence : deux liens sur un même UART (l'un en TX, l'autre en RX) seront refusés ; aucune config réelle ne le fait (`test_peer_link` le fait par commodité, hors de ce contrôle).
- Une suite, `test_cfg_check` (env à part, le hook ComBus seulement parce que `drv_dev.h` atteint les identifiants générés).

**Sous-étape 2, l'early stage et l'arrêt net.**
- **`early_boot()`** (`machines/init/early/`), appelé en tête de `setup()`, avant `machine_init()` : le port de debug (`Serial`, quels que soient les flags), puis, sauf `NO_BOOT_CFG_CHECK`, la table des ports (`boardCfg`), les devices DC (`checkDrvHwConfig`), les servos (`checkSrvHwConfig`), les liens (`combus_link_check`), un connecteur par usage. Un problème : l'arrêt net.
- **L'arrêt net** (`core/system/hw/check/cfg_halt.h`, en-tête seul, pour que le registre des broches l'appelle dans tous les envs qui l'ont) : garde jusqu'à 24 problèmes (au-delà, comptés), les réaffiche toutes les 5 s sur `Serial`, ne rend jamais la main, un `delay()` à chaque tour.
- **`checkDrvHwConfig` et `checkSrvHwConfig`** rapportent au lieu de logger, et ne sont plus appelés par l'init : l'early stage les lance une fois. La fonction morte `checkHwConfig()` de `hw_init.cpp` (et son `while(1)`) est retirée.
- **« its expander is not registered » quitte `dc_dev_problem`** : un fait de l'init, pas de la config. Il devient `dc_dev_expander_ready()`, que l'init des drivers appelle (le device sauté, un log). Une attache PWM refusée (`DcMotorCore::attach()`) saute aussi le device, avec un log : une panne.
- **Pour l'étape (e) des feux, `pin_reg` change** (branche `light-rework`) : ses deux `while (true)` (un conflit critique, le registre plein) passent par l'arrêt net, avec le problème gardé ; le conflit non critique garde son comportement (`false`, le périphérique sauté) jusqu'à la sous-étape 4 (tout conflit en arrêt net). Son API ne change pas.
- **Limite** : la raison d'un lien refusé est écrite au log par `combus_link_check()`, filtrée par les flags de debug ; l'arrêt net en garde le nom seulement.

**Le rangement du contrôle** (propriétaire, 2027-01-01, proposition 1) : tout le contrôle au boot est dans un seul dossier, `core/system/hw/check/` : `cfg_check` (la table des ports, les usagers), `cfg_halt.h` (l'arrêt), `dc_check` (`dc_dev_problem()`, `checkDrvHwConfig()`, sortis de `dc_backend` et `drv_dev`), `srv_check` (`srv_dev_problem()`, `checkSrvHwConfig()`, sortis de `srv_dev`). Les modules des devices ne gardent que leur fonctionnement. Restent à leur place : la règle d'un lien (`combus_link_check`, au ComBus) et celle d'un port (`board_port_problem`, avec le port). Les suites Unity restent dans `test/`. Écarté : un dossier `check/` dans chaque thème (il demanderait de découper `dev/` par thème d'abord). Le reste du rangement (des sous-dossiers par thème) se fera en fin de codage. Consigne du propriétaire : un code le moins intrusif possible. Pour l'étape (e) des feux : `pin_reg.cpp` n'y change que le chemin de son include (`check/cfg_halt.h`) ; `port_provider.h`, une ligne de doc corrigée (un fournisseur absent : le device sauté à l'init, plus refusé au boot).

**Le rangement de `dev/`** (propriétaire, 2027-01-01) : un sous-dossier par famille. `dev/dc/` : `dc_device.h` (le type), `dc_backend` (le backend de hw_update), `dc_drv` (l'init des drivers, ex `drv_dev` ; `drv_dev_backend()` devient `dc_drv_backend()`). `dev/srv/` : `srv_device.h` (le type), `srv_drv` (l'init des servos, ex `srv_dev`). `dev/sig/` : `sig_dev`. `dev/switch/` : `switch_dev`, gardé tel quel (`switchDevInit()` n'est appelé nulle part : à trancher au ménage (e)). `dev_channel.h` reste à la racine de `dev/`, commun à tous. `ShakerCfg` (un type de config du son) passe avec ses presets : `core/config/hw/shaker_cfg.h`. Supprimés, du ménage (e) avancé : `esc_dev` (jamais inclus), `shaker_dev.cpp` (vide), `hw/drv.h` (sans usager). Le rôle `PinOwner::Esc` reste, pour (e). Le nom en `_device` désigne le type, celui en `_drv` l'init. Les mentions des anciens noms dans les WIP et les archives ne sont pas réécrites (historique).

**Sous-étape 3, l'indicateur d'erreur de la carte** (propriétaire, 2027-01-01 : « une GPIO en static constexpr dans le fichier de config » ; une première version, une fiche `BoardIndicator` par port, avec son contrôle et son en-tête, a été retirée : une seconde implémentation pour une LED).
- **La déclaration, en clair** dans le fichier de la carte : `ErrIndicatorPin` (`-1` : aucun) et `ErrIndicatorActiveHigh`. Une LED ou un buzzer actif (un buzzer passif demanderait un PWM). L'`ESP32_8M_6S` donne la LED de sa devboard, GPIO2 (la broche de commande de M-4B), active haute. Pas de contrôle de la broche : une broche fausse ne clignote pas, le log reste.
- **Dans l'arrêt** (`cfg_halt.h`, rien d'autre) : l'early stage le prend avant ses contrôles ; l'arrêt le fait battre, trois éclats de 150 ms, une pause de 1 s, la liste toujours réaffichée toutes les 5 s ; l'early stage réussi le rend (éteint, la broche en entrée, son état de reset ; un log `[EARLY] indicator of errors released: GPIO2`). Le registre des broches ne l'a jamais vu : M-4B la réclame à l'init sans conflit. Un arrêt venu plus tard (le registre, à l'init) n'a plus d'indicateur.
- **Sous `NO_BOOT_CFG_CHECK`**, pas d'indicateur : sans contrôle, l'early stage ne s'arrête jamais.
- **`Board` et `boardCfg` supprimés** (propriétaire, 2027-01-01) : jamais lus avant l'étape (c), ils doublaient l'accès aux tables. Une carte se décrit par des noms, que `boards.h` choisit avec son fichier : `boardPorts[]` et `PORT_COUNT`, `comPorts[]` et `COM_PORT_COUNT`, `ErrIndicatorPin`, ses autres tables. L'early stage les lit directement. Son `infoName` n'était lu nulle part : supprimé.
- **Limite** : pendant l'arrêt, GPIO2 bouge aussi l'entrée de commande du pont M-4B. Ses lignes EN et SLP restent à leur état de reset (en entrée) : le pont doit rester coupé par ses rappels, à vérifier sur la carte (Rc4).

**Sous-étape 4, un conflit de broches en arrêt net** (Rc5). Les drivers DC (7 réclamations) et les servos (1) réclament en `critical`, comme les UART des liens ; les lignes partagées gardent leur `sharedPin` (le cas partagé passe avant le conflit dans `pin_claim`). Le code de secours (« device sauté ») est retiré. `pin_reg` : ni son API ni son code ne changent, sa doc dit la règle (à noter pour l'étape (e) des feux). Restent non critiques : les appels hors machine (aucun aujourd'hui).
