# Rupture PC Edition — prototype d'import UE 5.6
Objectif : 2560×1440, résolution interne 100 %, TSR, Lumen GI et reflets, Virtual Shadow Maps, DX12 SM6. Les paramètres du jeu sont dans Config/DefaultGameUserSettings.ini. Le rendu de l'éditeur dépend de la taille de sa fenêtre. Les réglages 1440p sont une cible, non une mesure de FPS.

## Démarrage Windows
Installer Unreal Engine 5.6 via Epic Games Launcher, Node.js 22 et Python 3 avec PATH. Cloner le dépôt complet (données BFC incluses), puis lancer **unreal/Lancer-Rupture-Unreal-2K.bat**. Le script télécharge les fichiers PBR 2048 px d'ambientCG, génère les maillages et lance Unreal avec le script d'import. Pour un export local sans éditeur : node --experimental-default-type=module unreal/Tools/export-bfc.mjs --resolution 2K. 4K disponible avec --resolution 4K. 1K est un test hors ligne (992 px utiles), pas un rendu 2K.

## Portage
Le secteur initial couvre les tuiles 0_-5 et 0_-6 (2 x 64 km²), autour de L'Abergement-Sainte-Colombe. Le worker natif fournit relief corrigé, routes, toits, eau, ponts et volumes. L'export est en glTF mètres Y-up, origine Lambert93 locale, conversion automatique Unreal à l'import. Un fichier par couche et tuile ; textures PBR base color, normale et rugosité glTF, orthophoto si disponible. Les GLB personnalisés et les données de panneaux, arbres, cultures, haies sont conservés dans le paquet, mais pas encore placés dans Unreal. Les finitions procédurales du navigateur, les enseignes spécifiques, les voitures, le GPS et la physique Rapier ne sont pas portés. Chaos Vehicles est activé pour la suite, aucun véhicule natif n'est actuellement construit. Le niveau permet une inspection visuelle, pas encore une édition automobile jouable. Lumen et Nanite ne garantissent pas le photoréalisme ; les modèles et matériaux devront encore être enrichis.

## Validation
GitHub Actions teste export 1K et 2K et vérifie les maillages et dimensions des textures. Unreal Editor n'est pas installé dans le runner : import, collisions, éclairage, taille et orientation doivent être confirmés sur Windows. Respecter les crédits de bfc/data/README.md (IGN Licence Ouverte, OSM ODbL, assets CC0 et modèles Meshy CC BY). Les exports restent locaux.

## Profil portable
Sur ROG Ally X, privilégier 1920×1080 (écran natif) et résolution interne 70–85 % avec TSR si nécessaire, plutôt que forcer 1440p. Le profil 1440p est destiné à un écran/PC compatible. Aucune garantie de 60 FPS.
