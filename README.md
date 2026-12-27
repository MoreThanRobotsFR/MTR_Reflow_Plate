# MTR Reflow Plate

> [!WARNING]
> **Warning: this build runs on 230 V mains, with no tested thermal safety in the firmware.**
>
> - The repository schematic connects the heating cell to **230 V** through a solid-state relay.
> - **230 V mains voltage is lethal.** Use a suitable mains fuse, protective earth, insulation, strain relief, and a closed enclosure. Never work on the mains side while it is live.
> - Firmware before version 1.3.0 does not detect a failed probe and sets no maximum temperature. If the probe reads too low, the heater can stay on. Version 1.3.0 adds these protections, but they have never been tested on a board.
> - A failed solid-state relay can stay closed. The software can then no longer turn the heater off.
> - Before version 1.3.0, the web interface has no password: anyone on the same network can start the heater. Version 1.3.0 requires one, but the connection is not encrypted.
>
> A thermal fuse that is independent of the firmware is essential: do not use this build without one, and never leave it unattended.
>
> Based on the code and schematic. Nothing has been verified on the actual build.

> [!WARNING]
> **Avertissement : montage en 230 V, sans sécurité thermique éprouvée dans le firmware.**
>
> - Le schéma du dépôt relie la cellule chauffante au **230 V**, à travers un relais statique.
> - **Le 230 V est mortel.** Prévoyez un fusible secteur adapté, la mise à la terre, une isolation, un serre-câble et un boîtier fermé. Ne travaillez jamais sur la partie secteur sous tension.
> - Avant la version 1.3.0, le firmware ne détecte pas une sonde en panne et ne fixe aucune température maximale. Si la sonde indique une valeur trop basse, la chauffe peut rester active. La version 1.3.0 ajoute ces protections, mais elles n'ont jamais été essayées sur carte.
> - Un relais statique en panne peut rester fermé. Le logiciel ne peut alors plus couper la chauffe.
> - Avant la version 1.3.0, l'interface web n'a pas de mot de passe : toute personne connectée au même réseau peut lancer la chauffe. La version 1.3.0 en exige un, mais l'échange n'est pas chiffré.
>
> Un fusible thermique indépendant du firmware est indispensable : n'utilisez pas ce montage sans lui, et ne le laissez jamais sans surveillance.
>
> Constat établi à partir du code et du schéma. Rien n'a été vérifié sur le montage réel.

<p align="center">
<img src="https://img.shields.io/badge/Last_commit-november_2023-yellow" />
&nbsp;
<img src="https://img.shields.io/badge/Build-passing-Lime" />
&nbsp;
<img src="https://img.shields.io/badge/Licence-MIT-orange" />
&nbsp;
<a href="https://bmc.link/MoreThanRobots" target="_blank"><img src="https://img.shields.io/badge/Buy_me_a_coffe-$-blue" /></a>
</p>

## Sécurité de la chauffe (firmware 1.3.0, non testé sur carte)

> [!IMPORTANT]
> **Firmware 1.3.0 : non testé sur carte.** Il a été compilé, et sa logique testée sur ordinateur, rien de plus. L'avertissement ci-dessus reste valable jusqu'à un essai réel.
>
> **Un relais statique en panne reste souvent fermé. Le firmware ne peut alors rien couper, quelles que soient les protections ci-dessous.** Un fusible thermique indépendant, monté en série sur le secteur et fixé à la plaque, reste indispensable.
>
> *Firmware 1.3.0 has not been tested on the board. A failed solid-state relay often stays closed, and the firmware cannot turn the heater off in that case. An independent thermal fuse is still essential.*

Omron décrit le court-circuit comme le mode de panne principal de ses relais statiques, et demande de prévoir un autre moyen de couper la charge ([Solid State Relays Common Precautions](https://omronfs.omron.com/en_US/ecb/products/pdf/precautions_ssr.pdf)).

### Ce que fait le firmware
- **Arrêt par défaut** : le relais est coupé à la première ligne de `setup()`, avant le Wi-Fi et les fichiers. La chauffe ne démarre que sur une commande.
- **Sonde** : la chauffe est coupée si le MAX31865 signale un défaut, ne répond plus ou a redémarré, si la mesure est illisible, sous -10 °C, plus ancienne que 2 s, ou si elle saute de plus de 10 °C.
- **Température de coupure : 185 °C.** C'est une constante du firmware, que l'API ne peut pas changer. Les consignes vont de 0 à **170 °C**, le haut de la plage de pic de la pâte NC722 (155 à 170 °C, [fiche technique](./Docs/NC722-Solder-Paste-TDS.pdf), tableau « Reflow Parameter »). Une pâte qui demande plus de 170 °C ne convient pas à ce réglage.
- **Sonde décollée** : la chauffe est coupée si la plaque, à plus de 5 °C sous la consigne, ne gagne pas 3 °C en 30 s ou perd 5 °C.
- **Durée** : 8 min au plus pour les trois zones, et 10 min au plus pour toute chauffe, mode manuel compris.
- **Chien de garde** : si la boucle principale se fige 3 s, le relais est coupé et la carte redémarre à l'arrêt.
- **Bouton** : la chauffe s'arrête dès l'appui. Relâché entre 0,3 et 3 s, il remet le défaut à zéro. Tenu 3 s, il efface le Wi-Fi et le mot de passe.

Après un défaut, la chauffe reste **verrouillée**, même si l'alimentation est coupée puis rétablie. La remise à zéro est manuelle (bouton de la carte ou de l'interface). Elle est refusée tant que la mesure n'est pas saine ou que la plaque dépasse 170 °C, et elle ne relance jamais la chauffe. Le défaut s'affiche en haut de chaque page. La LED rouge et la LED de la carte clignotent.

### Mot de passe de l'interface
- **Au premier démarrage**, ouvrez `/setup` et choisissez un mot de passe de 10 à 64 caractères. Il n'y a pas de valeur par défaut, et aucune commande ne marche avant ce choix. L'identifiant est `mtr`.
- Le mot de passe protège le départ, l'arrêt du mode manuel, les réglages, la consigne, la remise à zéro d'un défaut et la mise à jour (`/update`). La carte n'en garde qu'une empreinte.
- **L'arrêt d'urgence reste libre** : le bouton en haut de chaque page et `POST /stop` marchent sans mot de passe. Lire la température et l'état aussi.
- **En cas d'oubli**, tenez le bouton de la carte 3 s. Le Wi-Fi est effacé en même temps.
- Les commandes passent en `POST`. Celles qui viennent d'un autre site sont refusées, ainsi que celles envoyées à un autre nom que l'adresse IP de la carte ou `mtr-reflow-plate.local`.
- La mise à jour est refusée pendant la chauffe, et la chauffe pendant la mise à jour.

**L'échange n'est pas chiffré.** Une personne qui écoute le réseau peut lire le mot de passe quand vous le choisissez, ou rejouer une commande. Le nombre d'essais n'est pas limité. Choisissez un mot de passe qui ne sert nulle part ailleurs, gardez la carte sur un réseau de confiance, et ne l'exposez jamais sur Internet. Tant que le mot de passe n'est pas choisi, toute personne du réseau peut le choisir à votre place : faites-le tout de suite. Le portail Wi-Fi du premier démarrage est lui aussi ouvert.

*The exchange is not encrypted: use a trusted network only, never expose the board to the Internet.*

### Limites connues
- Les délais et les écarts ci-dessus sont des choix de conception, pas des mesures. Ils sont à ajuster après un essai réel.
- Si la sonde se décolle au début d'une montée, la plaque peut chauffer jusqu'à 30 s sans être mesurée.
- Un fil `RTDIN+` coupé donne une mesure imprévisible, parfois non détectée. La fiche du MAX31865 (p. 21) conseille une résistance de 10 MΩ entre `RTDIN+` et `BIAS`.
- `analogWrite` commande le relais à 1 kHz. Un relais à passage par zéro ne commute qu'à chaque demi-période du secteur (10 ms à 50 Hz) : la puissance peut ne pas suivre la valeur demandée. Ce point n'est ni corrigé ni mesuré.
- Pendant la mise sous tension, avant le démarrage du firmware, la broche `4` n'est pas pilotée par le programme. Une résistance de rappel vers la masse sur la commande du relais est conseillée.

### Tests sur ordinateur
La logique de sécurité est dans `Firmware/MTR_Reflow_Plate/lib/ReflowSafety`, sans dépendance matérielle. Un compilateur C suffit :
```
sh Firmware/MTR_Reflow_Plate/test/host/run.sh
```

## Description du projet
Le projet MTR Reflow Plate est un contrôleur de température pour une plaque de refusion. Il permet de réguler la température de la plaque et de suivre les différentes zones de température lors du processus de refusion.

<p align="center">
<img src="./Images/plate.PNG" alt="MTR Reflow Plate" width="500"/>
</p>

## Plateforme matériel
La plateforme matérielle utilisée est l'ESP32 DevKit V1, un microcontrôleur à base de WiFi et Bluetooth intégré. Elle est utilisée en combinaison avec un capteur de température PT100 K avec un MAX31865 et un corps chauffant.

<p align="center">
<img src="./Images/items.PNG" alt="ESP32, MAX31865 and heating element" width="500"/>
</p>

## Installation du firmware
Le code du firmware se trouve dans le répertoire "fireware".

### Prérequis
- La version du logiciel Arduino IDE utilisée doit être compatible avec l'ESP32.
- Les bibliothèques suivantes doivent être installées via le gestionnaire de bibliothèques d'Arduino :
  - Wire
  - SPI
  - SPIFFS
  - [ESPmDNS](https://github.com/espressif/arduino-esp32/tree/master/libraries)
  - [AutoPID](https://github.com/r-downing/AutoPID)
  - [Adafruit_MAX31865](https://github.com/adafruit/Adafruit_MAX31865)
  - [ESPAsyncWebServer](https://github.com/me-no-dev/ESPAsyncWebServer)
  - [AsyncElegantOTA](https://github.com/ayushsharma82/AsyncElegantOTA)
  - [ESPConnect](https://github.com/ayushsharma82/ESPConnect)
  - [ESPAsyncTCP](https://github.com/me-no-dev/ESPAsyncTCP)
  - [Adafruit_BusIO](https://github.com/adafruit/Adafruit_BusIO)
  
  *(`ESPAsyncTCP` et `Adafruit_BusIO` ne sont pas inclus dans le code source du firmware, mais sont nécessaire pour compiler le code. La bibliothèque `ESPmDNS` est incluse dans le package ESP32 pour Arduino IDE)*

Utilisez les copies du dossier `lib` : celle d'ESPConnect est corrigée, car l'originale laisse la configuration du Wi-Fi ouverte sans mot de passe.

### Configuration du matériel
1. Connectez le capteur de température MAX31865 à l'ESP32 comme suit :
   - CS du MAX31865 à la broche `5` 
   - MOSI du MAX31865 à la broche `23` 
   - MISO du MAX31865 à la broche `19` 
   - CLK du MAX31865 à la broche `18` 
2. Connectez le corps chauffant à la broche `4`
3. Connectez le bouton reset à la broche `15` (facultatif) : il arrête aussi la chauffe
4. Connectez les leds d'état (facultatif) :
    - LED verte à la broche `12` (dernière etape du processus de refusion)
    - LED rouge à la broche `14` (temperature atteinte ; clignote en cas de défaut, avec la LED de la carte, broche `2`)
    - LED bleue à la broche `27` (processus de refusion en cours)
    - LED blanche à la broche `26` (processus de refusion en pause)
    - LED jaune à la broche `32` (mode manuel activé)

### Compiler avec PlatformIO
Dans `Firmware/MTR_Reflow_Plate`. La version de la plateforme est fixée dans `platformio.ini`. Il faut envoyer le firmware **et** les fichiers de l'interface :
```
pio run -t upload
pio run -t uploadfs
```

### Téléchargement et configuration du firmware
1. Téléchargez le code source du firmware depuis le répertoire "fireware".
2. Ouvrez le fichier "MTR_Reflow_Plate/fireware/src/main.cpp" dans l'IDE Arduino.
3. Modifiez les paramètres de température et de durée des différentes zones selon vos besoins.
4. Compilez et téléchargez le code sur l'ESP32.
4. Si vous souhaitez personnaliser le nom du réseau et le mot de passe WiFi, connectez vous au reseau WiFi "MTR_XXXX" et accédez au portail captif en entrant l'adresse `http://mtr-reflow-plate.local/` dans votre navigateur Web.

### Connexion WiFi avec Portail Captif et Mise à jour OTA

La plaque de refusion MTR utilise la bibliothèque ESPConnect.h pour gérer la connexion WiFi avec portail captif, simplifiant ainsi le processus de configuration du réseau. La bibliothèque AsyncElegantOTA.h permet quant à elle la mise à jour OTA du firmware de la plaque de refusion de manière pratique et sans fil. Ces fonctionnalités offrent une expérience utilisateur améliorée en facilitant la connexion à un réseau WiFi et en permettant la mise à jour du firmware en quelques étapes simples.

## Utilisation de l'interface utilisateur
Lorsque le firmware est correctement chargé sur l'ESP32, vous pouvez accéder à l'interface utilisateur depuis un navigateur Web en entrant l'adresse IP attribuée à l'ESP32.

L'interface utilisateur dispose de plusieurs fonctionnalités :
- **Temperature**: Affiche la valeur actuelle de la température.
- **SET Params**: Permet de définir les paramètres de température et de durée des différentes zones.
- **START**: Démarre le processus de refusion selon les paramètres définis.
- **STOP**: Arrête le processus de refusion.
- **MANU**: Permet de passer en mode de contrôle manuel de la température.
- **Chart**: Affiche un graphique des températures mesurées.

## Exemple de code pour l'utilisation de l'API REST
Il est possible de contrôler la refusion en utilisant l'API REST fournie par l'ESP32.

Les commandes demandent le mot de passe (authentification Digest) et l'en-tête `X-MTR-Request`. `curl` demande le mot de passe :
```
curl --digest -u mtr -H "X-MTR-Request: 1" -X POST http://mtr-reflow-plate.local/start
curl -X POST http://mtr-reflow-plate.local/stop
```

Voici quelques exemples d'utilisation de l'API REST :
- Récupérer la température actuelle :
  ```
  GET /readTemperature
  ```
- Récupérer la consigne de température actuelle :
  ```
  GET /readSetPoint
  ```
- Définir les paramètres de température et de durée des différentes zones :
  ```
  POST /params
  Content-Type: application/x-www-form-urlencoded
  
  temps_zone_preheating=100000&temperature_zone_preheating=80&temps_zone_recirculation=100000&temperature_zone_recirculation=120&temps_zone_reflow=10000&temperature_zone_reflow=150&temperature_zone_cooling=23
  ```
Pour plus d'informations sur l'utilisation de l'API REST, veuillez consulter le fichier [Firmware/MTR_Reflow_Plate/data/README.md](./Firmware/MTR_Reflow_Plate/data/README.md).

## Documentation de l'interface web

### Introduction
L'interface web de la plaque de refusion MTR permet de visualiser la température actuelle, de contrôler le mode de fonctionnement (automatique ou manuel) et de configurer les paramètres de refusion. Cette documentation présente les pages principales de l'interface : index.html, manu.html et chart.html.

### index.html
La page index.html est la page d'accueil de l'interface web de la plaque de refusion MTR. Elle permet de visualiser la température actuelle, de configurer les paramètres de refusion et de contrôler le démarrage et l'arrêt du processus de refusion. La page comprend les sections suivantes :

- **Température actuelle** : Affiche la température actuelle de la plaque de refusion en degrés Celsius.
- **Configuration des paramètres** : Permet de définir les temps et les températures de chaque zone de refusion (préchauffage, recirculation, refusion et refroidissement).
- **Boutons de contrôle** : Permettent de démarrer ou d'arrêter le processus de refusion, ainsi que de passer en mode manuel.
- **Affichage des paramètres** : Affiche les paramètres de refusion actuels.

<p align="center">
<img src="./Images/index.png" alt="index.html" width="500"/>
</p>

### manu.html
La page manu.html permet de contrôler la plaque de refusion en mode manuel. Elle affiche la température actuelle et permet de définir une température manuelle. La page comprend les sections suivantes :

- **Température actuelle** : Affiche la température actuelle de la plaque de refusion en degrés Celsius.
- **Définition de la température manuelle** : Permet de définir une température manuelle pour la plaque de refusion.
- **Boutons de contrôle** : Permettent de démarrer ou d'arrêter le chauffage ou le refroidissement de la plaque de refusion.

<p align="center">
<img src="./Images/manu.png" alt="manu.html" width="500"/>
</p>

### chart.html
La page chart.html affiche un graphique en temps réel de la température de la plaque de refusion. Le graphique est mis à jour automatiquement toutes les quelques secondes et affiche la température actuelle ainsi que la température de consigne. La page comprend les sections suivantes :

- **Graphique de température** : Affiche le graphique en temps réel de la température de la plaque de refusion et de la température de consigne.

<p align="center">
<img src="./Images/chart.png" alt="chart.html" width="800"/>
</p>

### Conclusion
L'interface web de la plaque de refusion MTR offre une visualisation claire de la température actuelle de la plaque, ainsi que des fonctionnalités de contrôle et de configuration pour le processus de refusion. Les pages index.html, manu.html et chart.html fournissent une interface conviviale pour interagir avec la plaque de refusion et surveiller le processus de refusion en temps réel.

## Auteur
Ce projet a été développé par Ciciliano Altmann pour MTR (MoreThanRobots).

## Licence
Ce projet est distribué sous licence MIT. Veuillez consulter le fichier "LICENSE" pour plus d'informations.
