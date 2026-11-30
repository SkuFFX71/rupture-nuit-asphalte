# Rupture World Engine 1.0 RC4

Ouvrir [World Engine](https://skuffx71.github.io/rupture-nuit-asphalte/bfc/world-engine/).
Choisir une commune et un rayon, puis générer. Les huit familles de façade sont des estimations déterministes, fondées sur la morphologie et les codes disponibles, jamais une identification certaine du bâtiment réel.

Le ZIP contient les fichiers de toiture existants fusionnés et un dictionnaire réservé `__facades` (ID du bâtiment -> {family, variant, source}). Le runtime lit ce dictionnaire via le chargeur natif des toitures; les matériaux sont procéduraux (pierre, brique, enduit, métal et colombage stylisé), et les détails instanciés varient par famille. Les profils LiDAR, emprises, routes, modèles GLB et bâtiments spéciaux sont préservés. Un rapport JSON permet d'auditer l'export. Le comparatif est schématique, pas une capture du jeu. Le code n'applique aucun patch automatiquement.

Pour appliquer: travailler sur une branche dédiée, vérifier que les fichiers sources n'ont pas changé depuis l'export, utiliser exclusivement le script de fusion apply-world-patch.py (simulation puis --apply), ne jamais extraire le ZIP directement par-dessus le dépôt, contrôler les différences des manifestes et profils, tester le jeu et ses collisions avant publication. Ne pas écraser un patch concurrent. Les données existantes conservent leurs licences; consulter bfc/Sources.html.

Limites: génération de toits rectangulaires seulement; pas de téléchargement LiDAR ni de textures photographiques, pas de reconstruction fidèle des ouvertures réelles. Un rayon n'est pas un contour administratif. 

## V0.3
Le mode de prévisualisation `?worldengine=1` applique les familles automatiquement à la volée (sans écrire les tuiles). Les profils explicites restent prioritaires. Atlas couleur/normalGL/rugosité 1536 × 1024, cinq matériaux partagés, repli procédural si absent. Matériaux CC0, références dans le catalogue. Le shader ajoute des salissures et une humidité basse estimée. Import local : `python -m pip install Pillow`, puis `python tools/build-world-materials.py`. Un workflow GitHub tente également l'import ; vérifier son résultat et la publication Pages avant de considérer les images installées. Pour appliquer un ZIP sans écraser les profils existants : `python tools/apply-world-patch.py patch.zip` (simulation), puis ajouter `--apply`. Utiliser une branche dédiée et tester. Les modèles et routes ne sont pas reconstruits automatiquement par cette version.

## V0.4 – Lots et acquisition géographique
Ajouter jusqu’à 12 communes dans la file, choisir un rayon et lancer l’audit ou la génération. Limite de 48 tuiles par lot pour protéger la mémoire du navigateur et rester compatible avec l’importateur ZIP. Les tuiles communes sont téléchargées une fois. Les chiffres d’audit sont à l’échelle de la tuile entière et ne prouvent pas que les données détaillées recouvrent le secteur.

Le bouton « Exporter le plan d’acquisition IGN » crée un JSON de requêtes WMS MNT et orthophotos, en Lambert-93. Installer Pillow (`py -3 -m pip install Pillow`) puis `py -3 tools/fetch-world-sources.py world-engine-ign-plan.json` pour vérifier le plan, et ajouter `--execute` pour télécharger par lots (40 requêtes maximum par défaut). Le dossier de sortie `world-engine-sources` contient les fichiers et leurs métadonnées spatiales et SHA-256. Les fichiers sources ne sont pas automatiquement convertis en tuiles de jeu. Aucun changement dans le runtime du jeu par cette version.

## Version 1.0 RC4 – atelier de production
- V0.5 : conversion de rasters IGN MNT et MNS GeoTIFF en profils de toiture simples. Installer `py -3 -m pip install numpy rasterio` puis `py -3 tools/fit-world-lidar.py --mnt terrain.tif --mns surface.tif --tile 0_-5 --output lidar.zip`. Les rasters doivent être EPSG:2154, résolution <=1 m, et se recouvrir. Les requêtes IGN V0.4 à 4 m sont destinées au relief, **pas** aux toits. Le convertisseur ne télécharge pas encore les dalles haute résolution automatiquement. Les profils existants restent prioritaires. Les résultats sont des ajustements estimés source 0. Importer via apply-world-patch.py après vérification.
- V0.6 : haies cartographiées, proposition de jardins et arbres, ajout de clôtures dans le Studio. Les propositions ne tiennent pas compte des limites cadastrales ni de tous les obstacles.
- V0.7 : sélection des commerces et lieux publics du catalogue réel, recentrage, édition de style de bâtiment. Pas de reproduction exacte de leurs façades ou logos.
- V0.8 : bibliothèque de mobilier paramétrique (banc, lampadaire, poubelle, panneau), placement contrôlé à proximité des bâtiments et des routes.
- V0.9 : Studio avec plan géographique, vue axonométrique 3D rotative, zoom, style de façade, annulation des ajouts.
- V1.0 RC4 : export GLB géoréférencé localement (origine Lambert-93 et verticale dans extras) et JSON projet. Les GLB sont indépendants, non intégrés automatiquement au runtime de Rupture. Le générateur territorial conserve son export natif pour les toits/façades et l'importateur conservateur. Les façades modifiées dans le Studio sont exportables en patch natif conservateur (les styles déjà enregistrés restent prioritaires). Aucun code du jeu n'a été modifié.
- Limites : scène limitée à 150–600 m, modèles colorés simplifiés, terrain du jeu non corrigé, objets de mobilier et jardins non relevés, pas de rendu PBR dans le Studio, pas d'intérieurs, import du projet JSON avec validation des objets.

RC2 : les surfaces publiques cartographiées sont affichées et exportées, le catalogue réel des repères est décodé, les projets JSON peuvent être rouverts et les nouvelles façades éditées sont exportables au format natif. Les objets GLB restent à intégrer manuellement.

RC3 : correction du produit vectoriel NumPy 2D et contrôles de forme/valeurs, protection des chargements simultanés et exclusion des surfaces publiques lors du placement. Tests LiDAR, export natif et navigateur séparés pour isoler les défauts.

RC4 : signalement explicite des couches facultatives absentes, nettoyage des aperçus au rechargement, import JSON plus tolérant aux entrées invalides, limite de 75 000 bâtiments par génération navigateur et tests d'export réels renforcés. La couche public-surfaces est facultative et absente du dépôt lors du test RC3 : ne pas considérer les parkings comme vérifiés dans ce cas.
