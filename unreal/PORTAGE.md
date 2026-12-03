# Portage navigateur → Unreal

Cible : retrouver les fonctions de Rupture BFC dans le jeu Windows natif. Livrer un installateur, pas un kit source. Faire la compilation et les essais sur un poste Windows équipé d’Unreal ; ne pas enregistrer un PC personnel comme runner du dépôt public.

| Fonction BFC | État du projet Unreal |
| --- | --- |
| Monde régional | Import des données et terrain en secteurs présents ; données vérifiées hors moteur. Vérifier les raccords, les trous de collision et les lieux reconnaissables en jeu. |
| Conduite et caméra | Conduite maison par défaut. Un mode d’essai natif Chaos Vehicles est branché au code de Rupture ; il nécessite une voiture Chaos configurée et une validation dans Unreal. |
| Voitures et piétons IA | Itinéraires et modèles importés. Les comportements, distances de chargement et collisions restent à valider en jeu. |
| Déplacements | Destinations prédéfinies et téléportation dans le code. Recherche d’adresse, guidage routier et personnage jouable à porter. |
| Activités | La carrière et les courses du navigateur ne sont pas présentes dans le mode libre Unreal. Porter course, checkpoints, chronomètre, résultats puis progression et garage. |
| Ambiance et dégâts | Éclairage de base à l’import. La parité météo, nuit, détails urbains et dégâts n’est pas acquise. |
| Livraison Windows | Script de build et tests d’installation présents. Pas de binaire vérifié. |

## Base de conduite recommandée

Utiliser la voiture déjà configurée du [modèle Vehicle d’Epic](https://dev.epicgames.com/documentation/unreal-engine/vehicle-template-in-unreal-engine), variante **Timetrial**, comme véhicule de référence. Elle permet de tester une voiture complète et une course sur sa carte d’origine avant de l’essayer dans Rupture. Aucun pack payant n’est nécessaire pour cette comparaison.

Chaos Vehicles est activé dans le fichier projet mais le véhicule actuel est un Pawn avec un châssis et des forces maison. Le remplacer par étapes, pas rajouter les deux simulations au même châssis. Garder l’ancien mode tant que le nouveau n’a pas passé ses essais.

1. Tester le véhicule de référence hors de Rupture. Garder son squelette, son asset de collision, son animation de roues et ses réglages d’origine pour le premier essai.
2. Faire une carte d’essai indépendante à L’Abergement. Brancher la caméra, la lecture de vitesse, les contrôles manette, la réapparition et les protections du chargement régional au nouveau véhicule.
3. Comparer les deux bases sur la même route : départ, freinage, reprise après glisse, contre-braquage, pente et passage de secteur. Ne modifier le différentiel et les pneus qu’après avoir obtenu un comportement de référence reproductible. Vérifier que le changement ne casse pas la reprise d’une partie.
4. Monter ensuite une BMW M3 E30 du projet sur cette base. Les cinq voitures joueur du kit 2K sont actuellement des GLB à un maillage, sans squelette. Préparer les roues et le squelette plutôt que simplement substituer la carrosserie.

Un projet séparé déjà configuré avec drift est le [Game-Ready Vehicle System](https://houmancreates.com/vault/game-ready-vehicle-system/) pour UE 5.8.4. C’est une piste si le modèle Epic ne convient pas ; téléchargement réservé aux membres, droits des modèles à vérifier avant toute réutilisation. Aucun de ces fichiers tiers ne doit être ajouté au dépôt public par défaut.

## Lancer le mode d’essai Chaos sur Windows

Ce mode est destiné à un projet déjà compilé et à une carte régionale déjà importée. Aucun fichier du modèle Epic n’est livré avec la branche.

1. Dans Unreal 5.8, créer un projet **Games → Vehicle → Timetrial** sur D:. Vérifier que la voiture du modèle roule sur sa carte.
2. Dans le navigateur de contenu du modèle, repérer le Blueprint de la voiture à quatre roues, et utiliser **Asset Actions → Migrate** vers le dossier `Content` d’une copie du projet Rupture. Ne pas écraser d’actifs existants. L’essai utilise le contrôleur de Rupture, pas celui du modèle.
3. Copier la référence du Blueprint migré. L’option `RuptureVehicle` attend le chemin de sa classe générée : à une référence comme `/Game/Dossier/BP_Voiture.BP_Voiture`, ajouter `_C`. Les noms ci-dessous sont des exemples à remplacer par la référence réellement migrée.
4. Dans la console d’une session PIE de cette copie de Rupture :

```text
open /Game/Rupture/Pilot/Maps/L_Abergement_Region?game=/Script/RupturePC.RuptureChaosTrialGameMode?RuptureVehicle=/Game/Dossier/BP_Voiture.BP_Voiture_C
```

Le mode refuse une classe absente ou sans squelette, asset de collision et quatre roues configurées. Le chargement bloque la conduite jusqu’aux collisions du sol. Le mode d’essai reprend accélérateur, frein, direction, frein à main, caméra orbitale, R/Y pour récupérer la voiture et navigation G/T (croix droite/haut). Il réutilise le trafic de la carte. Pas de changement de véhicule, de profils de sauvegarde ou de courses dans ce mode pour l’instant. Pour revenir au mode normal, rouvrir la carte sans ces options.

### Lanceur de l’essai sur PC

Après compilation, import de la carte et migration du véhicule, exécuter `Lancer-Essai-Chaos.ps1` avec PowerShell dans le dossier `unreal`. Le lanceur ouvre la carte en mode jeu, sans saisir la commande dans Unreal. Il reconnaît par défaut `BP_VehicleAdvSportsCar` sous `/Game/VehicleTemplate/Blueprints/SportsCar/`. Si la référence est différente, fournir `-Vehicule <référence de la classe générée>`.

Le profil léger par défaut affiche en **1080p** avec une échelle de rendu de 75 %. `-Profil 720p` réduit la charge ; `-Profil 1440p` et `-Profil 4K` servent à comparer la netteté sur un écran adapté. Le profil 4K calcule l’image à 1080p puis l’agrandit : ce n’est pas du 4K natif. Aucun de ces profils n’a encore un résultat de performance validé dans Rupture. Ces réglages ne changent pas le mode de jeu normal.

Vérification disponible sans moteur :
```sh
c++ -std=c++17 -Wall -Wextra -Werror -pedantic unreal/Tests/chaos-inputs.cpp -o /tmp/rupture-chaos-inputs && /tmp/rupture-chaos-inputs
```

Ce test couvre les entrées de contrôle et le freinage imposé par la carte. Il ne valide pas la compilation Unreal, la réactivation de la simulation après chargement, le ressenti de conduite ni la caméra manette. Vérifier ces points, puis la transition de secteur, la téléportation et le trafic avec le véhicule migré. L’installateur normal n’inclut pas le modèle d’Epic : prévoir explicitement la cuisson des assets retenus et vérifier les droits avant toute publication.

## Critère de livraison

Compiler avec Unreal sur Windows, lancer le jeu autonome, tester les commandes et les principaux parcours, puis installer sur un environnement propre et relancer sans éditeur. Un export de données réussi n’est pas un test de conduite, et un test automatique sans rendu ne valide pas les sensations ni les performances.
