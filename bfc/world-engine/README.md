# Rupture World Engine 0.4

Ouvrir [World Engine](https://skuffx71.github.io/rupture-nuit-asphalte/bfc/world-engine/).
Choisir une commune et un rayon, puis générer. Les huit familles de façade sont des estimations déterministes, fondées sur la morphologie et les codes disponibles, jamais une identification certaine du bâtiment réel.

Le ZIP contient les fichiers de toiture existants fusionnés et un dictionnaire réservé `__facades` (ID du bâtiment -> {family, variant, source}). Le runtime lit ce dictionnaire via le chargeur natif des toitures; les matériaux sont procéduraux (pierre, brique, enduit, métal et colombage stylisé), et les détails instanciés varient par famille. Les profils LiDAR, emprises, routes, modèles GLB et bâtiments spéciaux sont préservés. Un rapport JSON permet d'auditer l'export. Le comparatif est schématique, pas une capture du jeu. Le code n'applique aucun patch automatiquement.

Pour appliquer: travailler sur une branche dédiée, vérifier que les fichiers sources n'ont pas changé depuis l'export, extraire le dossier bfc à la racine du dépôt, contrôler les différences des manifestes et profils, tester le jeu et ses collisions avant publication. Ne pas écraser un patch concurrent. Les données existantes conservent leurs licences; consulter bfc/Sources.html.

Limites: génération de toits rectangulaires seulement; pas de téléchargement LiDAR ni de textures photographiques, pas de reconstruction fidèle des ouvertures réelles. Un rayon n'est pas un contour administratif. 

## V0.3
Le mode de prévisualisation `?worldengine=1` applique les familles automatiquement à la volée (sans écrire les tuiles). Les profils explicites restent prioritaires. Atlas couleur/normalGL/rugosité 1536 × 1024, cinq matériaux partagés, repli procédural si absent. Matériaux CC0, références dans le catalogue. Le shader ajoute des salissures et une humidité basse estimée. Import local : `python -m pip install Pillow`, puis `python tools/build-world-materials.py`. Un workflow GitHub tente également l'import ; vérifier son résultat et la publication Pages avant de considérer les images installées. Pour appliquer un ZIP sans écraser les profils existants : `python tools/apply-world-patch.py patch.zip` (simulation), puis ajouter `--apply`. Utiliser une branche dédiée et tester. Les modèles et routes ne sont pas reconstruits automatiquement par cette version.

## V0.4 – Lots et acquisition géographique
Ajouter jusqu’à 12 communes dans la file, choisir un rayon et lancer l’audit ou la génération. Limite de 48 tuiles par lot pour protéger la mémoire du navigateur et rester compatible avec l’importateur ZIP. Les tuiles communes sont téléchargées une fois. Les chiffres d’audit sont à l’échelle de la tuile entière et ne prouvent pas que les données détaillées recouvrent le secteur.

Le bouton « Exporter le plan d’acquisition IGN » crée un JSON de requêtes WMS MNT et orthophotos, en Lambert-93. Installer Pillow (`py -3 -m pip install Pillow`) puis `py -3 tools/fetch-world-sources.py world-engine-ign-plan.json` pour vérifier le plan, et ajouter `--execute` pour télécharger par lots (40 requêtes maximum par défaut). Le dossier de sortie `world-engine-sources` contient les fichiers et leurs métadonnées spatiales et SHA-256. Les fichiers sources ne sont pas automatiquement convertis en tuiles de jeu. Aucun changement dans le runtime du jeu par cette version.
