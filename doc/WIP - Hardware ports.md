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
6. **Un refus est un arrêt muet** : `while (true)` ([pin_reg.cpp:126](../src/core/system/hw/pin_reg.cpp#L126), [:141](../src/core/system/hw/pin_reg.cpp#L141), [hw_init.cpp:29](../src/machines/init/hw/hw_init.cpp#L29)), contre la règle du projet (une alerte ou un blocage au boot, remonté par le retour de santé) ; le watchdog peut redémarrer en boucle.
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
- **Ce qu'aucun en-tête ne dit** : les broches de strapping (0, 2, 5, 12, 15), les broches de la flash (6 à 11), la règle de l'ADC2 avec le WiFi. Source : la fiche technique et le manuel de référence d'Espressif (texte, pas de format machine).
- **D'autres familles de contrôleurs** : ST publie « STM32 Open Pin Data » (un XML de chaque broche et de ses fonctions alternatives, celui de CubeMX) ; Zephyr décrit le brochage de nombreux MCU en devicetree (`pinctrl`). Un modèle si le projet sort un jour de l'ESP32.

**Décidé le 2026-12-29** (propriétaire) : **un fichier par contrôleur, gardé dans le projet et soigné**, ses listes faites au cas par cas. La forme reste à écrire. **Piste** : une table par puce, chaque ligne avec sa source ; la partie lisible par un programme vérifiée contre les en-têtes SoC du framework installé (un test qui les lit), le reste (strapping, flash, ADC2) écrit à la main depuis la fiche technique, sa référence à côté.

---

## 4. La carte son, l'épreuve

À faire quand la norme est posée : son schéma PDF, puis sa description par IA, comme le ferait un utilisateur du grand public. On en tirera un guide : décrire une carte à partir de son schéma.

## 5. Questions ouvertes

1. Le découpage du chantier : les pistes 1 à 3 d'abord (décrire la carte son proprement), ou tout le paquet ?
2. La carte son a son propre firmware : une carte du nœud, son propre `envCfg` et sa propre table de ports ?
3. La forme du fichier d'un contrôleur (§3, un fichier par contrôleur, décidé) : ses colonnes, et ce qu'un test vérifie contre les en-têtes SoC.
