# Rupture World Engine 0.2

Ouvrir [World Engine](https://skuffx71.github.io/rupture-nuit-asphalte/bfc/world-engine/).
Choisir une commune et un rayon, puis générer. Les huit familles de façade sont des estimations déterministes, fondées sur la morphologie et les codes disponibles, jamais une identification certaine du bâtiment réel.

Le ZIP contient les fichiers de toiture existants fusionnés et un dictionnaire réservé `__facades` (ID du bâtiment -> {family, variant, source}). Le runtime lit ce dictionnaire via le chargeur natif des toitures; les matériaux sont procéduraux (pierre, brique, enduit, métal et colombage stylisé), et les détails instanciés varient par famille. Les profils LiDAR, emprises, routes, modèles GLB et bâtiments spéciaux sont préservés. Un rapport JSON permet d'auditer l'export. Le comparatif est schématique, pas une capture du jeu. Le code n'applique aucun patch automatiquement.

Pour appliquer: travailler sur une branche dédiée, vérifier que les fichiers sources n'ont pas changé depuis l'export, extraire le dossier bfc à la racine du dépôt, contrôler les différences des manifestes et profils, tester le jeu et ses collisions avant publication. Ne pas écraser un patch concurrent. Les données existantes conservent leurs licences; consulter bfc/Sources.html.

Limites: génération de toits rectangulaires seulement; pas de téléchargement LiDAR ni de textures photographiques, pas de reconstruction fidèle des ouvertures réelles. Un rayon n'est pas un contour administratif. 
