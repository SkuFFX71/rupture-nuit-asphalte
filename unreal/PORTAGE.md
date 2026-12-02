# Portage navigateur → Unreal

Cible : retrouver les fonctions de Rupture BFC dans le jeu Windows natif. Livrer un installateur, pas un kit source. Faire la compilation et les essais sur un poste Windows équipé d’Unreal ; ne pas enregistrer un PC personnel comme runner du dépôt public.

| Fonction BFC | État du projet Unreal |
| --- | --- |
| Monde régional | Import des données et terrain en secteurs présents ; données vérifiées hors moteur. Vérifier les raccords, les trous de collision et les lieux reconnaissables en jeu. |
| Conduite et caméra | Châssis Chaos générique et suspension par rayons, caméra et commandes configurées. Le module n’utilise pas encore le composant de conduite Chaos Vehicles. |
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

## Critère de livraison

Compiler avec Unreal sur Windows, lancer le jeu autonome, tester les commandes et les principaux parcours, puis installer sur un environnement propre et relancer sans éditeur. Un export de données réussi n’est pas un test de conduite, et un test automatique sans rendu ne valide pas les sensations ni les performances.
