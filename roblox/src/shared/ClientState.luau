-- État partagé entre les LocalScripts du joueur (le même module est renvoyé à chaque require côté client).
return {
	inCar = false,
	speedKmh = 0,
	carName = "",
	handbrake = false,
}
