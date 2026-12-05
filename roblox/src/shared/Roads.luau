-- Réseau routier du Méridien (version Roblox simplifiée).
-- Toutes les routes sont plates (y = 0) ; la chaussée fait WIDTH studs de large.
-- 1 stud ≈ 0,28 m : la carte fait environ 450 m de côté entre les bords du périphérique.

local Roads = {}

Roads.WIDTH = 40
Roads.TOP = 1 -- hauteur du dessus de la chaussée

local function P(x, z)
	return Vector3.new(x, 0, z)
end
Roads.P = P

-- lights = true : lampadaires le long de la route
Roads.Lines = {
	{ name = "Périphérique", lights = true, points = { P(-800, -800), P(800, -800), P(800, 800), P(-800, 800), P(-800, -800) } },
	{ name = "Avenue Nord-Sud", lights = true, points = { P(0, -800), P(0, 800) } },
	{ name = "Avenue Est-Ouest", lights = true, points = { P(-800, 0), P(800, 0) } },
	{ name = "Route de la Côte", points = { P(0, 400), P(150, 300), P(300, 450), P(450, 300), P(600, 500), P(800, 400) } },
	{ name = "Route des Collines", points = { P(0, -300), P(200, -200), P(350, -450), P(550, -300), P(650, -600), P(800, -500) } },
	{ name = "Route de la Forêt", points = { P(-800, 500), P(-600, 300), P(-400, 550), P(-200, 300), P(0, 500) } },
}

-- Quadrillage de la ville (quart sud-ouest)
for _, c in ipairs({ -600, -400, -200 }) do
	table.insert(Roads.Lines, { name = "Rue " .. -c, points = { P(c, -800), P(c, 0) } })
	table.insert(Roads.Lines, { name = "Boulevard " .. -c, points = { P(-800, c), P(0, c) } })
end

Roads.Segments = {}
for _, line in ipairs(Roads.Lines) do
	for i = 1, #line.points - 1 do
		table.insert(Roads.Segments, { a = line.points[i], b = line.points[i + 1], line = line })
	end
end

-- Point de route le plus proche : renvoie (point, direction unitaire du tronçon, distance horizontale)
function Roads.nearest(pos)
	local p = Vector3.new(pos.X, 0, pos.Z)
	local best, bestDir, bestD = nil, nil, math.huge
	for _, s in ipairs(Roads.Segments) do
		local ab = s.b - s.a
		local t = math.clamp((p - s.a):Dot(ab) / ab:Dot(ab), 0, 1)
		local q = s.a + ab * t
		local d = (p - q).Magnitude
		if d < bestD then
			best, bestDir, bestD = q, ab.Unit, d
		end
	end
	return best, bestDir, bestD
end

function Roads.distance(pos)
	local _, _, d = Roads.nearest(pos)
	return d
end

return Roads
