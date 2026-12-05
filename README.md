# Rupture · Le Méridien

Jeu de conduite 3D pour navigateur. Le Méridien est une région originale de 12 × 12 km, avec environ 80 km de routes entre littoral, ville, vallée et montagne. Dix épreuves jalonnent la carte. Bats les six rivaux pour progresser dans le classement.

La [page Bourgogne–Franche-Comté](https://skuffx71.github.io/rupture-nuit-asphalte/bfc/) propose une carrière en BMW 116i. Une première victoire et quatre podiums ouvrent la Blacklist, puis une partie à deux par invitation. La région se visite en voiture et à pied. La carte propose aussi des départs vers Grand Est, Île-de-France, Centre-Val de Loire et Auvergne-Rhône-Alpes. Les sources et le format des tuiles sont documentés dans [bfc/data](bfc/data/README.md).

Une patrouille de police circule dans la région : un excès de vitesse sous ses yeux ou un accident provoqué déclenche une poursuite. Arrêté, tu paies une amende ; si tu sèmes la police (plus aucune voiture à moins de 230 m pendant 12 s), tu touches une prime. Le jour et la nuit suivent la vraie course du soleil en Bourgogne–Franche-Comté, une journée passant en une heure ; la touche **N** choisit l’heure (automatique, matin, midi, coucher de soleil, nuit). Les phares s’allument au crépuscule.

En conduite, la touche **O** fait passer l’ESP de *actif* à *Sport* puis *coupé*. Comme sur une vraie voiture, l’ESP freine une roue et réduit les gaz mais ne tourne jamais le volant à ta place. Un volant (Logitech, Thrustmaster, Fanatec, Moza) braque en direct, sans l’aide de vitesse réservée au clavier et à la manette.

Après la première victoire, **Carrière → Atelier** donne accès au moteur, aux trains roulants et à la carrosserie. L’aperçu 3D et les valeurs de puissance et de couple permettent de comparer les pièces avant leur installation. En exploration, le menu Pause donne accès à la carrière à la manette.

Dans **Carte régionale**, cherche une rue ou une adresse, puis sélectionne l’empreinte d’une habitation pour en faire ton repère. Le bouton **Mon repère** permet de rejoindre la route proche. La fonction utilise la Géoplateforme de l’IGN et les bâtiments cartographiés du secteur.

## Version Roblox

Le dossier [roblox](roblox/README.md) contient une version simplifiée du jeu pour Roblox. Elle comprend une carte générée par script, six rivaux, la police, un garage de cinq voitures et une sauvegarde. Pour l'installer, colle [`roblox/Installer-Studio.lua`](roblox/Installer-Studio.lua) dans la barre de commande de Roblox Studio, puis clique sur Jouer. Le projet suit aussi la structure Rojo.

## Bourgogne–Franche-Comté sur PC et ROG Ally X

- [Jouer dans le navigateur](https://skuffx71.github.io/rupture-nuit-asphalte/bfc/).
- [Télécharger la version Windows](https://github.com/SkuFFX71/rupture-nuit-asphalte/releases/latest). Extrais l’archive Bourgogne–Franche-Comté et lance `Lancer.bat` avec Python 3.
- [Ouvrir le mode Créateur](https://skuffx71.github.io/rupture-nuit-asphalte/bfc/?createur=1). Le bouton **Créateur** permet d’ajouter des euros du jeu à la sauvegarde locale.

## Contribuer au jeu

Crée un fork, place tes changements sur une branche puis ouvre une pull request. La version Bourgogne–Franche-Comté démarre dans [bfc/index.html](bfc/index.html). Le terrain et le chargement de la carte sont dans [bfc/region.js](bfc/region.js) et [bfc/mapgen.js](bfc/mapgen.js). Le [dossier bfc/cars](bfc/cars/README.md) contient les modèles texturés ajoutés à cette version et explique comment proposer un véhicule ou une texture.

## Jouer sur Windows ou ROG Ally X

1. Télécharge `Rupture-HD-Windows-v0.3.0.zip` depuis la page Releases.
2. Choisis **Extraire tout**, puis ouvre **Rupture HD.html** dans Edge ou Chrome.
3. Choisis une voiture et sélectionne **Jouer** avec le mode **Exploration** actif.

Le jeu fonctionne hors ligne une fois extrait. Sur ROG Ally X, utilise le mode Manette pour les commandes intégrées. Le classement, les chronos et les réglages du garage sont enregistrés dans le navigateur utilisé.

| Action | Clavier | Manette Xbox |
| --- | --- | --- |
| Accélérer / freiner et reculer à l’arrêt | ↑ / ↓ | RT / LT |
| Tourner | ← / → | Stick gauche |
| Frein à main | Espace | A |
| Carte et épreuves | M | Affichage (View) |
| Lancer l’épreuve à proximité | E | B |
| Changer de caméra | C | X |
| Replacer la voiture | R | Y |
| Pause | Échap | Menu |

Choisis une épreuve dans la carte pour afficher sa direction et sa distance. Rejoins la balise, arrête-toi près du départ, puis lance l’épreuve. Les épreuves de drift comptent les travers contrôlés et les autres épreuves mesurent le temps. Le classement de la carte indique le prochain rival à défier.

Les 17 fiches techniques du garage incluent leurs sources. Les BMW M3 E46, M2 F87 et M4 G82 disposent de modèles texturés. Les autres voitures et les décors du Méridien utilisent des modèles simplifiés et des éléments générés dans le jeu.

Les conditions et crédits des éléments inclus figurent dans `Licences.txt`.
