-- Interface : compteur, argent, classement des rivaux, épreuves, garage, police, GPS.
-- Touches : V voiture · R replacer · G garage · M épreuves · Maj frein à main · Espace sortir.
-- Manette : flèche haut voiture · Y replacer · flèche gauche garage · Affichage épreuves · X frein à main.

local Players = game:GetService("Players")
local ReplicatedStorage = game:GetService("ReplicatedStorage")
local RunService = game:GetService("RunService")
local UserInputService = game:GetService("UserInputService")
local ContextActionService = game:GetService("ContextActionService")

local player = Players.LocalPlayer
local shared = ReplicatedStorage:WaitForChild("Rupture")
local Config = require(shared:WaitForChild("Config"))
local ClientState = require(shared:WaitForChild("ClientState"))
local remoteFolder = shared:WaitForChild("Remotes")

local R = {}
for _, name in ipairs({ "RequestCar", "Garage", "GetProfile", "Profile", "RaceState", "CancelRace", "PoliceState", "Notify", "OpenPanel" }) do
	R[name] = remoteFolder:WaitForChild(name)
end

------------------------------------------------------------------------
-- Outils
------------------------------------------------------------------------
local ORANGE = Color3.fromRGB(255, 140, 40)
local PANEL = Color3.fromRGB(12, 14, 20)
local WHITE = Color3.new(1, 1, 1)
local GREY = Color3.fromRGB(170, 175, 190)

local function make(className, props, parent)
	local obj = Instance.new(className)
	for k, v in pairs(props) do
		obj[k] = v
	end
	obj.Parent = parent
	return obj
end

local function corner(obj, radius)
	make("UICorner", { CornerRadius = UDim.new(0, radius or 10) }, obj)
end

local function panel(props, parent)
	props.BackgroundColor3 = props.BackgroundColor3 or PANEL
	props.BackgroundTransparency = props.BackgroundTransparency or 0.2
	props.BorderSizePixel = 0
	local frame = make("Frame", props, parent)
	corner(frame)
	return frame
end

local function text(props, parent)
	props.BackgroundTransparency = 1
	props.Font = props.Font or Enum.Font.GothamBold
	props.TextColor3 = props.TextColor3 or WHITE
	props.TextSize = props.TextSize or 16
	props.TextXAlignment = props.TextXAlignment or Enum.TextXAlignment.Left
	return make("TextLabel", props, parent)
end

local function button(label, props, parent)
	props.BackgroundColor3 = props.BackgroundColor3 or ORANGE
	props.BorderSizePixel = 0
	props.AutoButtonColor = true
	props.Font = Enum.Font.GothamBold
	props.TextSize = props.TextSize or 15
	props.TextColor3 = props.TextColor3 or Color3.fromRGB(20, 12, 4)
	props.Text = label
	local b = make("TextButton", props, parent)
	corner(b, 8)
	return b
end

local function formatTime(t)
	if not t then
		return "—"
	end
	local minutes = math.floor(t / 60)
	return string.format("%d:%04.1f", minutes, t - minutes * 60)
end

local function formatMoney(n)
	local s = tostring(math.floor(n or 0))
	local grouped = s:reverse():gsub("(%d%d%d)", "%1 "):reverse()
	grouped = grouped:gsub("^ ", "")
	return grouped .. " €"
end

local function meters(studs)
	local m = studs * Config.METERS_PER_STUD
	if m >= 1000 then
		return string.format("%.1f km", m / 1000)
	end
	return string.format("%d m", math.floor(m))
end

------------------------------------------------------------------------
-- Écran
------------------------------------------------------------------------
local gui = make("ScreenGui", {
	Name = "RuptureHUD",
	ResetOnSpawn = false,
	ZIndexBehavior = Enum.ZIndexBehavior.Sibling,
}, player:WaitForChild("PlayerGui"))

-- Argent et classement (en haut à gauche)
local info = panel({ AnchorPoint = Vector2.new(0, 0), Position = UDim2.new(0, 16, 0, 12), Size = UDim2.fromOffset(300, 64) }, gui)
local moneyLabel = text({ Position = UDim2.fromOffset(14, 8), Size = UDim2.new(1, -28, 0, 24), TextSize = 22, TextColor3 = ORANGE, Text = "…" }, info)
local rivalLabel = text({ Position = UDim2.fromOffset(14, 36), Size = UDim2.new(1, -28, 0, 20), TextSize = 14, TextColor3 = GREY, Text = "Chargement de la partie…" }, info)

-- Compteur (en bas au centre)
local speedo = panel({ AnchorPoint = Vector2.new(0.5, 1), Position = UDim2.new(0.5, 0, 1, -16), Size = UDim2.fromOffset(190, 84), Visible = false }, gui)
local speedLabel = text({ Size = UDim2.new(1, 0, 0, 52), Position = UDim2.fromOffset(0, 4), TextSize = 46, Font = Enum.Font.GothamBlack, TextXAlignment = Enum.TextXAlignment.Center, Text = "0" }, speedo)
local carLabel = text({ Size = UDim2.new(1, 0, 0, 20), Position = UDim2.fromOffset(0, 56), TextSize = 13, TextColor3 = GREY, TextXAlignment = Enum.TextXAlignment.Center, Text = "km/h" }, speedo)

-- Épreuve en cours (en haut au centre)
local racePanel = panel({ AnchorPoint = Vector2.new(0.5, 0), Position = UDim2.new(0.5, 0, 0, 12), Size = UDim2.fromOffset(340, 86), Visible = false }, gui)
local raceTitle = text({ Position = UDim2.fromOffset(14, 6), Size = UDim2.new(1, -28, 0, 20), TextSize = 14, TextColor3 = ORANGE, Text = "" }, racePanel)
local raceTimer = text({ Position = UDim2.fromOffset(14, 26), Size = UDim2.new(1, -28, 0, 32), TextSize = 30, Font = Enum.Font.GothamBlack, Text = "0:00.0" }, racePanel)
local raceInfo = text({ Position = UDim2.fromOffset(14, 60), Size = UDim2.new(1, -28, 0, 18), TextSize = 13, TextColor3 = GREY, Text = "" }, racePanel)

local countdownLabel = text({
	AnchorPoint = Vector2.new(0.5, 0.5),
	Position = UDim2.fromScale(0.5, 0.38),
	Size = UDim2.fromOffset(400, 140),
	TextSize = 120,
	Font = Enum.Font.GothamBlack,
	TextXAlignment = Enum.TextXAlignment.Center,
	TextStrokeTransparency = 0.3,
	Visible = false,
	Text = "",
}, gui)

-- Police
local policePanel = panel({
	AnchorPoint = Vector2.new(0.5, 0),
	Position = UDim2.new(0.5, 0, 0, 108),
	Size = UDim2.fromOffset(340, 72),
	BackgroundColor3 = Color3.fromRGB(20, 30, 90),
	Visible = false,
}, gui)
local policeTitle = text({ Position = UDim2.fromOffset(14, 6), Size = UDim2.new(1, -28, 0, 22), TextSize = 18, Font = Enum.Font.GothamBlack, Text = "POURSUITE" }, policePanel)
local function bar(y, color, caption)
	text({ Position = UDim2.fromOffset(14, y), Size = UDim2.fromOffset(70, 14), TextSize = 12, TextColor3 = GREY, Text = caption }, policePanel)
	local back = make("Frame", { Position = UDim2.fromOffset(86, y + 2), Size = UDim2.new(1, -100, 0, 10), BackgroundColor3 = Color3.fromRGB(0, 0, 0), BackgroundTransparency = 0.5, BorderSizePixel = 0 }, policePanel)
	corner(back, 5)
	local fill = make("Frame", { Size = UDim2.fromScale(0, 1), BackgroundColor3 = color, BorderSizePixel = 0 }, back)
	corner(fill, 5)
	return fill
end
local escapeBar = bar(32, Color3.fromRGB(80, 220, 120), "Semer")
local bustBar = bar(50, Color3.fromRGB(240, 70, 70), "Arrestation")

-- Messages
local toast = panel({ AnchorPoint = Vector2.new(0.5, 0), Position = UDim2.new(0.5, 0, 0.22, 0), Size = UDim2.fromOffset(420, 46), Visible = false }, gui)
local toastLabel = text({ Size = UDim2.new(1, -24, 1, 0), Position = UDim2.fromOffset(12, 0), TextSize = 16, TextWrapped = true, TextXAlignment = Enum.TextXAlignment.Center, Text = "" }, toast)
local toastId = 0
local function showToast(message, duration)
	toastId += 1
	local id = toastId
	toastLabel.Text = message
	toast.Size = UDim2.fromOffset(420, message:find("\n") and 70 or 46)
	toast.Visible = true
	task.delay(duration or 4, function()
		if toastId == id then
			toast.Visible = false
		end
	end)
end

-- Boutons (à droite) : utiles à la souris et sur mobile
local buttons = make("Frame", { AnchorPoint = Vector2.new(1, 0.5), Position = UDim2.new(1, -14, 0.45, 0), Size = UDim2.fromOffset(150, 300), BackgroundTransparency = 1 }, gui)
make("UIListLayout", { Padding = UDim.new(0, 8), SortOrder = Enum.SortOrder.LayoutOrder, VerticalAlignment = Enum.VerticalAlignment.Center }, buttons)
local function sideButton(label, order)
	return button(label, { Size = UDim2.new(1, 0, 0, 38), LayoutOrder = order, BackgroundTransparency = 0.1 }, buttons)
end
local carButton = sideButton("Voiture  [V]", 1)
local resetButton = sideButton("Replacer  [R]", 2)
local garageButton = sideButton("Garage  [G]", 3)
local racesButton = sideButton("Épreuves  [M]", 4)
local cancelButton = sideButton("Abandonner", 5)
cancelButton.BackgroundColor3 = Color3.fromRGB(200, 60, 60)
cancelButton.Visible = false
local handbrakeButton = sideButton("Frein à main", 6)
handbrakeButton.BackgroundColor3 = Color3.fromRGB(230, 230, 235)
handbrakeButton.Visible = UserInputService.TouchEnabled

------------------------------------------------------------------------
-- Fenêtres : garage et épreuves
------------------------------------------------------------------------
local function modal(title)
	local frame = panel({ AnchorPoint = Vector2.new(0.5, 0.5), Position = UDim2.fromScale(0.5, 0.5), Size = UDim2.new(0, 560, 0.8, 0), BackgroundTransparency = 0.05, Visible = false, ZIndex = 5 }, gui)
	make("UISizeConstraint", { MaxSize = Vector2.new(560, 520) }, frame)
	text({ Position = UDim2.fromOffset(18, 12), Size = UDim2.new(1, -80, 0, 30), TextSize = 24, Font = Enum.Font.GothamBlack, Text = title, ZIndex = 5 }, frame)
	local close = button("X", { AnchorPoint = Vector2.new(1, 0), Position = UDim2.new(1, -12, 0, 12), Size = UDim2.fromOffset(34, 34), ZIndex = 6 }, frame)
	close.MouseButton1Click:Connect(function()
		frame.Visible = false
	end)
	local list = make("ScrollingFrame", {
		Position = UDim2.fromOffset(12, 56),
		Size = UDim2.new(1, -24, 1, -68),
		BackgroundTransparency = 1,
		BorderSizePixel = 0,
		ScrollBarThickness = 6,
		AutomaticCanvasSize = Enum.AutomaticSize.Y,
		CanvasSize = UDim2.new(),
		ZIndex = 5,
	}, frame)
	make("UIListLayout", { Padding = UDim.new(0, 8), SortOrder = Enum.SortOrder.LayoutOrder }, list)
	return frame, list
end

local garageFrame, garageList = modal("Garage")
local racesFrame, racesList = modal("Épreuves · Classement des rivaux")

local profile = nil
local waypoint = nil -- { pos, label }

local function clear(list)
	for _, child in ipairs(list:GetChildren()) do
		if child:IsA("GuiObject") then
			child:Destroy()
		end
	end
end

local function statBar(parent, y, caption, value)
	text({ Position = UDim2.fromOffset(12, y), Size = UDim2.fromOffset(100, 14), TextSize = 12, TextColor3 = GREY, Text = caption, ZIndex = 6 }, parent)
	local back = make("Frame", { Position = UDim2.fromOffset(112, y + 3), Size = UDim2.fromOffset(200, 8), BackgroundColor3 = Color3.new(0, 0, 0), BackgroundTransparency = 0.4, BorderSizePixel = 0, ZIndex = 6 }, parent)
	corner(back, 4)
	local fill = make("Frame", { Size = UDim2.fromScale(math.clamp(value, 0.05, 1), 1), BackgroundColor3 = ORANGE, BorderSizePixel = 0, ZIndex = 7 }, back)
	corner(fill, 4)
end

local function renderGarage()
	clear(garageList)
	if not profile then
		return
	end
	for i, def in ipairs(Config.Cars) do
		local row = panel({ Size = UDim2.new(1, -8, 0, 104), LayoutOrder = i, BackgroundColor3 = Color3.fromRGB(28, 30, 40), BackgroundTransparency = 0, ZIndex = 5 }, garageList)
		local swatch = make("Frame", { Position = UDim2.fromOffset(12, 14), Size = UDim2.fromOffset(10, 22), BackgroundColor3 = def.color, BorderSizePixel = 0, ZIndex = 6 }, row)
		corner(swatch, 3)
		text({ Position = UDim2.fromOffset(30, 12), Size = UDim2.fromOffset(300, 26), TextSize = 19, Text = def.name, ZIndex = 6 }, row)
		statBar(row, 44, ("Vitesse %d km/h"):format(def.topSpeed), (def.topSpeed - 100) / 150)
		statBar(row, 62, "Accélération", def.accel / 65)
		statBar(row, 80, "Adhérence", (def.grip - 0.7) / 0.8)

		local owned = profile.owned[def.id]
		local selected = profile.selected == def.id
		local label, action, color
		if selected then
			label, color = "Au volant", Color3.fromRGB(80, 200, 120)
		elseif owned then
			label, action = "Choisir", "select"
		else
			label, action = "Acheter · " .. formatMoney(def.price), "buy"
			if profile.money < def.price then
				color = Color3.fromRGB(110, 110, 120)
			end
		end
		local b = button(label, { AnchorPoint = Vector2.new(1, 0.5), Position = UDim2.new(1, -12, 0.5, 0), Size = UDim2.fromOffset(170, 40), ZIndex = 6 }, row)
		if color then
			b.BackgroundColor3 = color
		end
		if action then
			b.MouseButton1Click:Connect(function()
				local ok, message = R.Garage:InvokeServer(action, def.id)
				showToast(message or (ok and "C'est fait." or "Impossible."))
			end)
		end
	end
end

local function renderRaces()
	clear(racesList)
	if not profile then
		return
	end
	for i, race in ipairs(Config.Races) do
		local beaten = race.order <= profile.rivals
		local available = race.order <= profile.rivals + 1
		local row = panel({ Size = UDim2.new(1, -8, 0, 84), LayoutOrder = i, BackgroundColor3 = Color3.fromRGB(28, 30, 40), BackgroundTransparency = 0, ZIndex = 5 }, racesList)
		text({
			Position = UDim2.fromOffset(12, 8),
			Size = UDim2.fromOffset(340, 24),
			TextSize = 18,
			Text = ("n°%d · %s"):format(race.rank, race.rival),
			TextColor3 = beaten and Color3.fromRGB(120, 220, 140) or (available and ORANGE or GREY),
			ZIndex = 6,
		}, row)
		local laps = race.laps > 1 and (" · %d tours"):format(race.laps) or ""
		text({ Position = UDim2.fromOffset(12, 32), Size = UDim2.fromOffset(340, 18), TextSize = 14, Text = race.name .. laps .. " · " .. meters(race.length), ZIndex = 6 }, row)
		text({
			Position = UDim2.fromOffset(12, 54),
			Size = UDim2.fromOffset(340, 18),
			TextSize = 13,
			TextColor3 = GREY,
			Text = ("Chrono à battre %s · Ton record %s · Prime %s"):format(formatTime(race.rivalTime), formatTime(profile.best[race.id]), formatMoney(race.reward)),
			ZIndex = 6,
		}, row)
		local label = beaten and "GPS · Rejouer" or (available and "GPS · Défier" or "Verrouillé")
		local b = button(label, { AnchorPoint = Vector2.new(1, 0.5), Position = UDim2.new(1, -12, 0.5, 0), Size = UDim2.fromOffset(140, 40), ZIndex = 6 }, row)
		if not available then
			b.BackgroundColor3 = Color3.fromRGB(110, 110, 120)
		else
			b.MouseButton1Click:Connect(function()
				waypoint = { pos = race.points[1], label = race.name }
				racesFrame.Visible = false
				showToast("GPS : départ de « " .. race.name .. " ». Arrête-toi dans la balise et appuie sur E.")
			end)
		end
	end
end

local function updateProfile(newProfile)
	profile = newProfile
	if not profile then
		return
	end
	moneyLabel.Text = formatMoney(profile.money)
	local nextRace = Config.Races[profile.rivals + 1]
	if nextRace then
		rivalLabel.Text = ("Rivaux battus %d/%d · Prochain : %s"):format(profile.rivals, #Config.Races, nextRace.rival)
	else
		rivalLabel.Text = "Champion du Méridien !"
	end
	if garageFrame.Visible then
		renderGarage()
	end
	if racesFrame.Visible then
		renderRaces()
	end
end

local function toggleGarage()
	racesFrame.Visible = false
	garageFrame.Visible = not garageFrame.Visible
	if garageFrame.Visible then
		renderGarage()
	end
end

local function toggleRaces()
	garageFrame.Visible = false
	racesFrame.Visible = not racesFrame.Visible
	if racesFrame.Visible then
		renderRaces()
	end
end

------------------------------------------------------------------------
-- Repère 3D (GPS et balises d'épreuve), visible seulement par ce joueur
------------------------------------------------------------------------
local markerAnchor = make("Part", { Name = "RepereGPS", Anchored = true, CanCollide = false, CanQuery = false, CanTouch = false, Transparency = 1, Size = Vector3.one }, workspace)
local markerGui = make("BillboardGui", { AlwaysOnTop = true, Size = UDim2.fromOffset(220, 46), StudsOffsetWorldSpace = Vector3.new(0, 14, 0), LightInfluence = 0, Enabled = false }, markerAnchor)
local markerText = text({ Size = UDim2.fromScale(1, 1), TextSize = 16, TextXAlignment = Enum.TextXAlignment.Center, TextStrokeTransparency = 0.3, Text = "" }, markerGui)
local column = make("Part", {
	Name = "Balise",
	Anchored = true,
	CanCollide = false,
	CanQuery = false,
	CanTouch = false,
	Shape = Enum.PartType.Cylinder,
	Size = Vector3.new(60, Config.Race.checkpointRadius * 2, Config.Race.checkpointRadius * 2),
	Material = Enum.Material.Neon,
	Color = ORANGE,
	Transparency = 1,
}, workspace)

------------------------------------------------------------------------
-- États réseau
------------------------------------------------------------------------
local race = nil

R.Profile.OnClientEvent:Connect(updateProfile)
task.spawn(function()
	local ok, initial = pcall(function()
		return R.GetProfile:InvokeServer()
	end)
	if ok and initial and not profile then
		updateProfile(initial)
	end
end)

R.Notify.OnClientEvent:Connect(function(message)
	showToast(message)
end)

R.OpenPanel.OnClientEvent:Connect(function(name)
	if name == "garage" and not garageFrame.Visible then
		toggleGarage()
	end
end)

R.RaceState.OnClientEvent:Connect(function(data)
	if data.phase == "finished" then
		race = nil
		local lines = {}
		if data.beat then
			table.insert(lines, ("Victoire contre %s ! %s (rival %s)"):format(data.rival, formatTime(data.time), formatTime(data.rivalTime)))
		else
			table.insert(lines, ("%s garde la tête : %s contre %s"):format(data.rival, formatTime(data.time), formatTime(data.rivalTime)))
		end
		local extra = "+" .. formatMoney(data.reward)
		if data.record then
			extra ..= " · Nouveau record"
		end
		if data.champion then
			extra ..= " · Tu es le nouveau n°1 du Méridien !"
		elseif data.newRival then
			extra ..= " · Rival suivant débloqué"
		end
		table.insert(lines, extra)
		showToast(table.concat(lines, "\n"), 7)
	elseif data.phase == "none" then
		race = nil
	else
		race = data
		waypoint = nil
	end
	racePanel.Visible = race ~= nil
	cancelButton.Visible = race ~= nil
	if race then
		raceTitle.Text = ("%s · contre %s"):format(race.name, race.rival)
	end
end)

local police = nil
R.PoliceState.OnClientEvent:Connect(function(data)
	if data.state == "start" then
		police = { escape = 0, bust = 0 }
		showToast("La police t'a vu ! Sème-la ou range-toi.")
	elseif data.state == "chase" then
		police = data
	elseif data.state == "escaped" then
		police = nil
		showToast("Police semée ! Prime : +" .. formatMoney(data.amount))
	elseif data.state == "busted" then
		police = nil
		showToast("Arrêté ! Amende : " .. formatMoney(data.amount))
	else
		police = nil
	end
	policePanel.Visible = police ~= nil
end)

------------------------------------------------------------------------
-- Commandes
------------------------------------------------------------------------
local function requestCar(mode)
	R.RequestCar:FireServer(mode)
end

carButton.MouseButton1Click:Connect(function()
	requestCar("spawn")
end)
resetButton.MouseButton1Click:Connect(function()
	requestCar("reset")
end)
garageButton.MouseButton1Click:Connect(toggleGarage)
racesButton.MouseButton1Click:Connect(toggleRaces)
cancelButton.MouseButton1Click:Connect(function()
	R.CancelRace:FireServer()
end)
handbrakeButton.InputBegan:Connect(function(input)
	if input.UserInputType == Enum.UserInputType.Touch or input.UserInputType == Enum.UserInputType.MouseButton1 then
		ClientState.handbrake = true
	end
end)
handbrakeButton.InputEnded:Connect(function(input)
	if input.UserInputType == Enum.UserInputType.Touch or input.UserInputType == Enum.UserInputType.MouseButton1 then
		ClientState.handbrake = false
	end
end)

local actions = {
	RuptureVoiture = { function() requestCar("spawn") end, Enum.KeyCode.V, Enum.KeyCode.DPadUp },
	RuptureReplacer = { function() requestCar("reset") end, Enum.KeyCode.R, Enum.KeyCode.ButtonY },
	RuptureGarage = { toggleGarage, Enum.KeyCode.G, Enum.KeyCode.DPadLeft },
	RuptureEpreuves = { toggleRaces, Enum.KeyCode.M, Enum.KeyCode.ButtonSelect },
}
for name, spec in pairs(actions) do
	local callback = spec[1]
	ContextActionService:BindAction(name, function(_, state)
		if state == Enum.UserInputState.Begin then
			callback()
		end
		return Enum.ContextActionResult.Sink
	end, false, spec[2], spec[3])
end

------------------------------------------------------------------------
-- Mise à jour à chaque image
------------------------------------------------------------------------
RunService.RenderStepped:Connect(function()
	-- Compteur
	speedo.Visible = ClientState.inCar
	if ClientState.inCar then
		speedLabel.Text = tostring(math.floor(ClientState.speedKmh + 0.5))
		carLabel.Text = "km/h · " .. ClientState.carName
	end

	local now = workspace:GetServerTimeNow()

	-- Épreuve
	if race then
		local remaining = race.startAt - now
		if race.phase == "countdown" or remaining > -0.8 then
			countdownLabel.Visible = true
			countdownLabel.Text = remaining > 0 and tostring(math.ceil(remaining)) or "GO !"
		else
			countdownLabel.Visible = false
		end
		raceTimer.Text = formatTime(math.max(0, now - race.startAt))
		local lap = race.laps > 1 and (" · Tour %d/%d"):format(race.lap, race.laps) or ""
		raceInfo.Text = ("Balise %d/%d%s · Rival %s"):format(race.index, race.total, lap, formatTime(race.rivalTime))
	else
		countdownLabel.Visible = false
	end

	-- Police
	if police then
		escapeBar.Size = UDim2.fromScale(math.clamp(police.escape or 0, 0, 1), 1)
		bustBar.Size = UDim2.fromScale(math.clamp(police.bust or 0, 0, 1), 1)
		policeTitle.Text = (police.bust or 0) > 0.05 and "POURSUITE · Ne t'arrête pas !" or "POURSUITE · Sème la police"
	end

	-- Repère
	local target, label
	if race and race.target then
		target, label = race.target, (race.index == race.total and "Arrivée" or ("Balise %d"):format(race.index))
	elseif waypoint then
		target, label = waypoint.pos, waypoint.label
	end
	local character = player.Character
	local root = character and character:FindFirstChild("HumanoidRootPart")
	if target then
		markerAnchor.Position = target
		column.CFrame = CFrame.new(target + Vector3.new(0, 30, 0)) * CFrame.Angles(0, 0, math.pi / 2)
		column.Transparency = race and 0.8 or 1
		markerGui.Enabled = true
		local distance = root and Vector3.new(root.Position.X - target.X, 0, root.Position.Z - target.Z).Magnitude or 0
		markerText.Text = ("▼ %s · %s"):format(label, meters(distance))
		if waypoint and not race and distance < 30 then
			waypoint = nil
		end
	else
		markerGui.Enabled = false
		column.Transparency = 1
	end
end)

showToast("Bienvenue au Méridien ! Va à la borne orange ou appuie sur V pour sortir ta voiture.", 6)
