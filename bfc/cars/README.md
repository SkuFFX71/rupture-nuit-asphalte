# Modèles 3D de Bourgogne–Franche-Comté

Le manifeste [models.js](models.js) associe l’identifiant de chaque voiture à son GLB, ses pivots de roues et ses masques de vitres et de feux. Le jeu utilise l’axe Y vers le haut et Z vers l’avant. Les distances sont en mètres.

Les BMW 116i, 118i et 120i partagent le même GLB E87. Leurs réglages de moteur, leurs prix et leurs peintures de départ restent propres à chaque version.

Les BMW M3 E30, M3 E92, M5 F90 et la Volkswagen Golf VIII R ont chacune leur GLB. Les textures intégrées comprennent la couleur de base, la carte combinée de rugosité et de métal, et les normales.

Pour proposer un modèle, ajoute un GLB autonome avec ses textures PBR intégrées et une entrée de manifeste dans une pull request. Indique dans la description l’identifiant, la source des images, la licence du modèle et les contrôles effectués en jeu. Une nouvelle motorisation avec la même carrosserie peut réutiliser une entrée existante.

Les références de la 116i et les crédits de son GLB figurent dans la [page Sources](../Sources.html).
