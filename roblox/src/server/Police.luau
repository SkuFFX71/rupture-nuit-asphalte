-- Deux patrouilles de police. Un excès de vitesse sous leurs yeux déclenche une poursuite.
-- Sème-les (hors de portée pendant quelques secondes) pour toucher une prime,
-- ou fais-toi arrêter (immobile près d'elles) et paie une amende.
-- Simplification : les voitures de police sont cinématiques et traversent le décor.

local RunService = game:GetService("RunService")
local ReplicatedStorage = game:GetService("ReplicatedStorage")

local shared = ReplicatedStorage:WaitForChild("Rupture")
local Config = require(shared:WaitForChild("Config"))

local Police = {}

local P = Config.Police
local HEIGHT = 3.3 -- hauteur du centre du châssis au-dessus du sol
local BLUE = Color3.fromRGB(40, 90, 255)
local DARK_BLUE = Color3.fromRGB(10, 18, 50)

local ctx = nil
local units = {}
local cooldowns = {}

local function v(x, z)
	return Vector3.new(x, HEIGHT, z)
end

local PATROLS = {
	{ v(-800, -800), v(800, -800), v(800, 800), v(-800, 800) },
	{ v(0, 0), v(0, -800), v(800, -800), v(800, 0), v(0, 0), v(0, 800), v(-800, 800), v(-800, 0) },
}

local function buildModel(name)
	local model = Instance.new("Model")
	model.Name = name
	local function add(partName, size, cframe, color, material, shape)
		local p = Instance.new("Part")
		p.Name = partName
		p.Size = size
		p.CFrame = cframe
		p.Color = color
		p.Material = material or Enum.Material.SmoothPlastic
		p.Shape = shape or Enum.PartType.Block
		p.Anchored = true
		p.CanCollide = false
		p.CanQuery = false
		p.CanTouch = false
		p.TopSurface = Enum.SurfaceType.Smooth
		p.BottomSurface = Enum.SurfaceType.Smooth
		p.Parent = model
		return p
	end
	local chassis = add("Chassis", Vector3.new(7, 1.6, 14), CFrame.new(), Color3.fromRGB(235, 236, 240))
	model.PrimaryPart = chassis
	add("Bande", Vector3.new(7.1, 0.5, 9), CFrame.new(0, 0.2, 0), BLUE)
	add("Habitacle", Vector3.new(6.2, 2.4, 6.6), CFrame.new(0, 2, 1.2), Color3.fromRGB(18, 22, 30), Enum.Material.Glass)
	add("Toit", Vector3.new(6, 0.3, 5.6), CFrame.new(0, 3.35, 1.4), Color3.fromRGB(235, 236, 240))
	local left = add("GyroG", Vector3.new(2.4, 0.6, 1.2), CFrame.new(-1.3, 3.8, 1.4), DARK_BLUE, Enum.Material.Neon)
	local right = add("GyroD", Vector3.new(2.4, 0.6, 1.2), CFrame.new(1.3, 3.8, 1.4), DARK_BLUE, Enum.Material.Neon)
	local glow = Instance.new("PointLight")
	glow.Color = BLUE
	glow.Range = 35
	glow.Brightness = 3
	glow.Enabled = false
	glow.Parent = left
	for _, x in ipairs({ -3.3, 3.3 }) do
		for _, z in ipairs({ -4.6, 4.6 }) do
			add("Roue", Vector3.new(1.4, 3, 3), CFrame.new(x, -1.8, z), Color3.fromRGB(22, 22, 26), nil, Enum.PartType.Cylinder)
		end
	end
	for _, face in ipairs({ Enum.NormalId.Left, Enum.NormalId.Right }) do
		local gui = Instance.new("SurfaceGui")
		gui.Face = face
		gui.SizingMode = Enum.SurfaceGuiSizingMode.PixelsPerStud
		gui.PixelsPerStud = 30
		gui.Parent = chassis
		local label = Instance.new("TextLabel")
		label.Size = UDim2.fromScale(1, 1)
		label.BackgroundTransparency = 1
		label.Text = "POLICE"
		label.TextScaled = true
		label.Font = Enum.Font.GothamBlack
		label.TextColor3 = BLUE
		label.Parent = gui
	end
	return model, left, right, glow
end

local function nearestWaypoint(unit)
	local best, bestD = 1, math.huge
	for i, p in ipairs(unit.path) do
		local d = (p - unit.pos).Magnitude
		if d < bestD then
			best, bestD = i, d
		end
	end
	return best
end

local function send(player, data)
	if player and player.Parent then
		ctx.remotes.PoliceState:FireClient(player, data)
	end
end

local function endChase(unit, data)
	local target = unit.target
	unit.target = nil
	unit.mode = "return"
	unit.wp = nearestWaypoint(unit)
	unit.escape, unit.bust = 0, 0
	if target then
		cooldowns[target] = os.clock()
		send(target, data or { state = "none" })
	end
end

function Police.release(player)
	for _, unit in ipairs(units) do
		if unit.target == player then
			endChase(unit)
		end
	end
end

function Police.isChased(player)
	for _, unit in ipairs(units) do
		if unit.target == player then
			return true
		end
	end
	return false
end

local function flatDistance(a, b)
	return Vector3.new(a.X - b.X, 0, a.Z - b.Z).Magnitude
end

local function move(unit, dt)
	local target, speed
	if unit.mode == "chase" then
		local car = unit.target and ctx.getCar(unit.target)
		if not car then
			endChase(unit)
			return
		end
		local p = car.PrimaryPart.Position
		target, speed = Vector3.new(p.X, HEIGHT, p.Z), P.chaseSpeed
	else
		target = unit.path[unit.wp]
		speed = unit.mode == "return" and P.patrolSpeed * 2 or P.patrolSpeed
		if (target - unit.pos).Magnitude < 4 then
			unit.mode = "patrol"
			unit.wp = unit.wp % #unit.path + 1
			target = unit.path[unit.wp]
		end
	end
	local delta = Vector3.new(target.X - unit.pos.X, 0, target.Z - unit.pos.Z)
	local dist = delta.Magnitude
	if unit.mode == "chase" and dist < 9 then
		dist = 0 -- on reste collé derrière la voiture
	end
	if dist > 0.05 then
		local dir = delta.Unit
		unit.pos += dir * math.min(dist, speed * dt)
		unit.dir = unit.dir:Lerp(dir, math.min(1, dt * 5))
		if unit.dir.Magnitude < 0.01 then
			unit.dir = dir
		end
	end
	unit.model:PivotTo(CFrame.lookAt(unit.pos, unit.pos + unit.dir.Unit))
end

local function tick(unit, dt)
	if unit.mode == "chase" then
		local player = unit.target
		local car = player and ctx.getCar(player)
		if not car or not player.Parent or ctx.inRace(player) then
			endChase(unit)
			return
		end
		local chassis = car.PrimaryPart
		local d = flatDistance(chassis.Position, unit.pos)
		local speed = chassis.AssemblyLinearVelocity.Magnitude

		if d > P.escapeDistance then
			unit.escape += dt
		else
			unit.escape = 0
		end
		if d < P.bustDistance and speed < P.bustSpeed then
			unit.bust += dt
		else
			unit.bust = math.max(0, unit.bust - dt)
		end

		if unit.escape >= P.escapeTime then
			local gained = ctx.Data.addMoney(player, P.escapeBonus)
			endChase(unit, { state = "escaped", amount = gained })
		elseif unit.bust >= P.bustTime then
			local profile = ctx.Data.get(player)
			local fine = profile and math.min(profile.money, P.fine) or 0
			ctx.Data.addMoney(player, -fine)
			endChase(unit, { state = "busted", amount = fine })
		else
			send(player, {
				state = "chase",
				escape = unit.escape / P.escapeTime,
				bust = unit.bust / P.bustTime,
				distance = d,
			})
		end
		return
	end

	-- Patrouille : repère un excès de vitesse à portée
	local limit = P.speedLimitKmh / Config.KMH_PER_STUD
	for _, player in ipairs(game:GetService("Players"):GetPlayers()) do
		local car = ctx.getCar(player)
		if car and ctx.isDriving(player) and not ctx.inRace(player) and not Police.isChased(player)
			and os.clock() - (cooldowns[player] or -math.huge) > P.cooldown then
			local chassis = car.PrimaryPart
			if flatDistance(chassis.Position, unit.pos) < P.sightDistance and chassis.AssemblyLinearVelocity.Magnitude > limit then
				unit.mode = "chase"
				unit.target = player
				unit.escape, unit.bust = 0, 0
				send(player, { state = "start" })
				break
			end
		end
	end
end

function Police.init(context)
	ctx = context
	local folder = Instance.new("Folder")
	folder.Name = "Police"
	folder.Parent = workspace

	for i, path in ipairs(PATROLS) do
		local model, left, right, glow = buildModel("Patrouille" .. i)
		local unit = {
			model = model,
			left = left,
			right = right,
			glow = glow,
			path = path,
			wp = 2,
			pos = path[1],
			dir = (path[2] - path[1]).Unit,
			mode = "patrol",
			escape = 0,
			bust = 0,
			flash = 0,
		}
		model:PivotTo(CFrame.lookAt(unit.pos, unit.pos + unit.dir))
		model.Parent = folder
		table.insert(units, unit)
	end

	RunService.Heartbeat:Connect(function(dt)
		for _, unit in ipairs(units) do
			move(unit, dt)
			-- Gyrophares
			if unit.mode == "chase" then
				unit.flash += dt
				local on = math.floor(unit.flash * 6) % 2 == 0
				unit.left.Color = on and BLUE or DARK_BLUE
				unit.right.Color = on and DARK_BLUE or BLUE
				unit.glow.Enabled = on
			elseif unit.flash ~= 0 then
				unit.flash = 0
				unit.left.Color = DARK_BLUE
				unit.right.Color = DARK_BLUE
				unit.glow.Enabled = false
			end
		end
	end)

	task.spawn(function()
		while true do
			local dt = task.wait(0.1)
			for _, unit in ipairs(units) do
				tick(unit, dt)
			end
		end
	end)

	game:GetService("Players").PlayerRemoving:Connect(function(player)
		Police.release(player)
		cooldowns[player] = nil
	end)
end

return Police
