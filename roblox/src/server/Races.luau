-- Épreuves contre les six rivaux (façon Blacklist).
-- Rejoins la balise de départ en voiture, lance l'épreuve, passe toutes les balises
-- et bats le chrono du rival pour débloquer le suivant.

local ReplicatedStorage = game:GetService("ReplicatedStorage")
local Players = game:GetService("Players")

local shared = ReplicatedStorage:WaitForChild("Rupture")
local Config = require(shared:WaitForChild("Config"))

local Races = {}

local ctx = nil
local active = {}

local function notify(player, text)
	ctx.remotes.Notify:FireClient(player, text)
end

local function send(player, st, extra)
	local race = st.race
	local data = {
		phase = st.phase,
		raceId = race.id,
		name = race.name,
		rival = race.rival,
		rivalTime = race.rivalTime,
		startAt = st.startAt,
		index = st.idx,
		total = #race.checkpoints,
		target = race.checkpoints[st.idx],
		lap = math.min(race.laps, math.floor((st.idx - 1) / race.perLap) + 1),
		laps = race.laps,
	}
	for k, v in pairs(extra or {}) do
		data[k] = v
	end
	ctx.remotes.RaceState:FireClient(player, data)
end

function Races.inRace(player)
	return active[player] ~= nil
end

function Races.cancel(player, reason)
	local st = active[player]
	if not st then
		return
	end
	active[player] = nil
	local car = ctx.getCar(player)
	if car and car.PrimaryPart.Anchored then
		car.PrimaryPart.Anchored = false
		pcall(function()
			car.PrimaryPart:SetNetworkOwner(player)
		end)
	end
	if player.Parent then
		ctx.remotes.RaceState:FireClient(player, { phase = "none" })
		if reason then
			notify(player, reason)
		end
	end
end

function Races.start(player, race)
	if active[player] then
		notify(player, "Tu es déjà en épreuve.")
		return
	end
	if not ctx.isDriving(player) then
		notify(player, "Monte dans ta voiture pour lancer l'épreuve (touche V).")
		return
	end
	local profile = ctx.Data.get(player)
	if not profile then
		return
	end
	if race.order > profile.rivals + 1 then
		local needed = Config.Races[profile.rivals + 1]
		notify(player, ("Bats d'abord %s (%s)."):format(needed.rival, needed.name))
		return
	end
	if ctx.Police.isChased(player) then
		notify(player, "Sème d'abord la police !")
		return
	end

	local car = ctx.getCar(player)
	local chassis = car.PrimaryPart
	local start, first = race.points[1], race.points[2]
	local pos = start + Vector3.new(0, 4, 0)
	chassis.Anchored = true
	car:PivotTo(CFrame.lookAt(pos, pos + (first - start).Unit))
	chassis.AssemblyLinearVelocity = Vector3.zero
	chassis.AssemblyAngularVelocity = Vector3.zero

	local st = {
		race = race,
		idx = 1,
		phase = "countdown",
		startAt = workspace:GetServerTimeNow() + Config.Race.countdown,
		outSince = nil,
	}
	active[player] = st
	send(player, st)

	task.delay(Config.Race.countdown, function()
		if active[player] ~= st then
			return
		end
		st.phase = "running"
		local current = ctx.getCar(player)
		if current and current.PrimaryPart.Anchored then
			current.PrimaryPart.Anchored = false
			pcall(function()
				current.PrimaryPart:SetNetworkOwner(player)
			end)
		end
		send(player, st)
	end)
end

local function finish(player, st)
	active[player] = nil
	local race = st.race
	local time = workspace:GetServerTimeNow() - st.startAt
	local profile = ctx.Data.get(player)
	if not profile then
		return
	end

	local beat = time <= race.rivalTime
	local alreadyBeaten = race.order <= profile.rivals
	local reward
	if beat and not alreadyBeaten then
		reward = race.reward
	elseif beat then
		reward = race.reward * Config.Economy.repeatShare
	else
		reward = race.reward * Config.Economy.lossShare
	end
	reward = math.floor(reward / 10) * 10

	local newRival = beat and race.order == profile.rivals + 1
	if newRival then
		profile.rivals = race.order
	end
	local best = profile.best[race.id]
	local record = best == nil or time < best
	if record then
		profile.best[race.id] = time
	end
	profile.money += reward
	ctx.Data.changed(player)

	send(player, st, {
		phase = "finished",
		time = time,
		beat = beat,
		reward = reward,
		record = record,
		newRival = newRival,
		champion = newRival and race.order == #Config.Races,
	})
end

function Races.init(context)
	ctx = context

	-- Balises de départ
	local folder = Instance.new("Folder")
	folder.Name = "Epreuves"
	for _, race in ipairs(Config.Races) do
		local start = race.points[1]
		local marker = Instance.new("Part")
		marker.Name = race.id
		marker.Anchored = true
		marker.CanCollide = false
		marker.CanQuery = false
		marker.CanTouch = false
		marker.Shape = Enum.PartType.Cylinder
		marker.Size = Vector3.new(40, 26, 26)
		marker.CFrame = CFrame.new(start + Vector3.new(0, 20, 0)) * CFrame.Angles(0, 0, math.pi / 2)
		marker.Material = Enum.Material.Neon
		marker.Color = Color3.fromRGB(255, 140, 40)
		marker.Transparency = 0.82

		local billboard = Instance.new("BillboardGui")
		billboard.Size = UDim2.fromOffset(240, 60)
		billboard.StudsOffsetWorldSpace = Vector3.new(0, 26, 0)
		billboard.MaxDistance = 600
		billboard.LightInfluence = 0
		billboard.Parent = marker
		local label = Instance.new("TextLabel")
		label.Size = UDim2.fromScale(1, 1)
		label.BackgroundTransparency = 1
		label.Font = Enum.Font.GothamBold
		label.TextScaled = true
		label.TextColor3 = Color3.new(1, 1, 1)
		label.TextStrokeTransparency = 0.4
		label.Text = ("Rival n°%d · %s\n%s"):format(race.rank, race.rival, race.name)
		label.Parent = billboard

		local prompt = Instance.new("ProximityPrompt")
		prompt.ActionText = "Lancer l'épreuve"
		prompt.ObjectText = race.name .. " contre " .. race.rival
		prompt.KeyboardKeyCode = Enum.KeyCode.E
		prompt.GamepadKeyCode = Enum.KeyCode.ButtonB
		prompt.HoldDuration = 0
		prompt.MaxActivationDistance = 28
		prompt.RequiresLineOfSight = false
		-- L'axe local X du cylindre est la verticale : on place l'invite au ras du sol
		local anchor = Instance.new("Attachment")
		anchor.Position = Vector3.new(-17, 0, 0)
		anchor.Parent = marker
		prompt.Parent = anchor
		prompt.Triggered:Connect(function(player)
			Races.start(player, race)
		end)

		marker.Parent = folder
	end
	folder.Parent = workspace

	ctx.remotes.CancelRace.OnServerEvent:Connect(function(player)
		Races.cancel(player, "Épreuve abandonnée.")
	end)
	Players.PlayerRemoving:Connect(function(player)
		active[player] = nil
	end)

	-- Suivi des balises
	task.spawn(function()
		while true do
			task.wait(0.1)
			for player, st in pairs(active) do
				if st.phase == "running" then
					local car = ctx.getCar(player)
					if not car or not ctx.isDriving(player) then
						st.outSince = st.outSince or os.clock()
						if os.clock() - st.outSince > Config.Race.leaveCarTimeout then
							Races.cancel(player, "Épreuve abandonnée : tu as quitté ta voiture.")
						end
					else
						st.outSince = nil
						local pos = car.PrimaryPart.Position
						local target = st.race.checkpoints[st.idx]
						if Vector3.new(pos.X - target.X, 0, pos.Z - target.Z).Magnitude < Config.Race.checkpointRadius then
							st.idx += 1
							if st.idx > #st.race.checkpoints then
								finish(player, st)
							else
								send(player, st)
							end
						end
					end
				end
			end
		end
	end)
end

return Races
