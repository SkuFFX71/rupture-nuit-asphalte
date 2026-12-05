# Rupture · version Roblox (simplifiée)

Adaptation légère de Rupture pour Roblox. Elle garde l'esprit du jeu : la conduite de nuit, six rivaux à battre dans l'ordre, la police, l'argent et le garage. Tout est généré par script, sans modèle 3D ni asset à importer.

## Contenu

- **La carte** : un Méridien miniature d'environ 450 m de côté. Il comprend un périphérique, deux avenues, une ville quadrillée, la route de la Côte (avec la plage et la mer), la route des Collines, une forêt et un tremplin. Des lampadaires bordent les grands axes et le garage se trouve au centre.
- **La conduite** : la physique est calculée côté client, avec suspension, adhérence, braquage selon la vitesse et frein à main pour drifter.
- **Six épreuves** : sprints et un circuit en deux tours, chacune contre un rival. Bats le chrono du rival n°6 pour débloquer le n°5, et ainsi de suite jusqu'au n°1.
- **La police** : deux patrouilles. Un excès de vitesse (plus de 95 km/h) sous leurs yeux déclenche une poursuite. Sème-les pour toucher une prime ; si tu restes arrêté près d'elles, tu paies une amende.
- **Le garage** : cinq voitures fictives, de la Citadine GT (gratuite) à la Supercar V8.
- **Le jour et la nuit** : une journée dure 24 minutes. Les phares et l'éclairage public s'allument au crépuscule.
- **La sauvegarde** : l'argent, les voitures, les rivaux battus et les records sont conservés avec DataStore.
- **Les plateformes** : le jeu se joue au clavier, à la manette et sur mobile (joystick tactile et boutons à l'écran).

## Installer dans Roblox Studio (sans rien installer d'autre)

1. Ouvre Roblox Studio et crée une place avec le modèle **Baseplate**.
2. Ouvre la barre de commande : **Affichage → Barre de commande** (*View → Command Bar*).
3. Copie tout le contenu de [`Installer-Studio.lua`](Installer-Studio.lua), colle-le dans la barre de commande et appuie sur **Entrée**.
4. Clique sur **Jouer** (F5).

L'installateur crée trois dossiers `Rupture` : un dans `ReplicatedStorage`, un dans `ServerScriptService` et un dans `StarterPlayer → StarterPlayerScripts`. Relancer l'installateur remplace ces dossiers.

Pour que la sauvegarde fonctionne dans Studio, publie la place puis active **Paramètres du jeu → Sécurité → Autoriser l'accès de Studio aux services d'API**. Sans cela, le jeu fonctionne mais ne sauvegarde rien.

## Avec Rojo (pour développer)

Le projet suit la structure Rojo standard (`default.project.json`) :

```
rojo serve        # puis « Connect » dans le plugin Rojo de Studio
rojo build -o Rupture.rbxlx
```

Après une modification dans `src/`, régénère l'installateur avec `python3 tools/build_installer.py`.

## Commandes

| Action | Clavier | Manette | Mobile |
| --- | --- | --- | --- |
| Accélérer / freiner, reculer | ↑ ↓ (ou touches de déplacement) | RT / LT | Joystick |
| Tourner | ← → (ou touches de déplacement) | Stick gauche | Joystick |
| Frein à main | Maj | X | Bouton « Frein à main » |
| Sortir sa voiture | V | Croix ↑ | Bouton « Voiture » |
| Replacer la voiture | R | Y | Bouton « Replacer » |
| Garage | G | Croix ← | Bouton « Garage » |
| Épreuves et GPS | M | Affichage | Bouton « Épreuves » |
| Lancer l'épreuve / ouvrir le garage | E | B | Toucher l'invite |
| Sortir de la voiture | Espace | A | Saut |

Si le « verrouillage Maj » de Roblox est activé dans tes paramètres, Maj sert aussi à verrouiller la caméra. Désactive-le ou utilise le bouton tactile ou la manette.

## Jouer une épreuve

1. Ouvre **Épreuves** (M), choisis le rival disponible et appuie sur **GPS**. Un repère indique le départ et sa distance.
2. Arrête-toi dans la colonne orange, toujours au volant, et appuie sur **E**.
3. Après le compte à rebours, passe les balises dans l'ordre. Le repère et la colonne lumineuse montrent la suivante.
4. Bats le chrono du rival pour gagner la prime et débloquer le rival suivant. Si tu perds, tu touches quand même une petite partie de la prime.

## Fichiers

| Fichier | Rôle |
| --- | --- |
| `src/shared/Config.luau` | Voitures, épreuves, rivaux, police, économie : **c'est ici qu'on équilibre le jeu** |
| `src/shared/Roads.luau` | Tracé des routes (partagé avec les épreuves et le GPS) |
| `src/server/Main.server.luau` | Point d'entrée : événements réseau, voitures, garage, jour/nuit |
| `src/server/MapBuilder.luau` | Génération de la carte |
| `src/server/CarFactory.luau` | Construction des voitures |
| `src/server/Races.luau` | Épreuves, balises, chronos, récompenses |
| `src/server/Police.luau` | Patrouilles et poursuites |
| `src/server/Data.luau` | Sauvegarde DataStore et classement (`leaderstats`) |
| `src/client/CarController.client.luau` | Physique de conduite |
| `src/client/Hud.client.luau` | Interface, GPS, commandes |

## Limites de cette version

- Les chronos des rivaux sont calculés à partir de la longueur du parcours et d'une vitesse moyenne (`rivalSpeed`). Aucun rival ne roule sur la piste. Ajuste `rivalSpeed` si une épreuve est trop facile ou trop dure.
- Les voitures de police suivent la route en patrouille mais coupent tout droit pendant une poursuite, en traversant le décor.
- La carte est plate, avec un seul tremplin.
- Les autres joueurs voient les voitures bouger, mais pas leurs roues tourner : l'animation des roues est locale.
- Le jeu n'a pas de son : il faudrait des identifiants d'assets audio Roblox.
